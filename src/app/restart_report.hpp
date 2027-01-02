#pragma once
#include <QObject>
#include <QString>
#include <QStringList>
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
// run before anything else does. Where nothing was recorded yet, the calls that look make no folder either. check() is the start-up check: it judges what the last run left and can wait on a slow drive, so it runs
// after the first picture. In safe mode it runs only when the person asks. Every call into the journal is made on one worker, one after
// the other. Nothing here touches a file on the calling thread, and an answer that is older than the newest request changes nothing.
//
// No text for the interface comes from here, only codes and names. `detail` in a result is for the log.
//
// announced(report) comes only from check(), and only for something new. Call announcementShown() once the person has it in front of them, or
// has closed the notice about it.
// Until then the next start announces again what is still open: a file that is kept, a damaged record, an operation whose result is
// unclear, also because its drive isn't connected. What was seen once isn't announced again when its drive goes and comes back. What the
// check could settle, an operation with a clear result or a file that it put back, is announced once in any case. Later, what is still kept can always be looked at in `kept`. report:
//   operations            [{kind, folder, done, failed, notStarted, unknown, unreachable, unknownPaths [..]}], at most kMaxOperations. The
//                         four numbers are all of its items; `unreachable` is part of `unknown`.
//                         Only `done` above zero: everything went through, and only the end of the operation wasn't recorded.
//                         withFolders: the change has a folder in it, or that isn't known. `notStarted` counts everything in a folder,
//                         and a folder can be done as one item, so with `done` above zero too it can be too high. Don't name it then
//                         apart, of a rename or a move, and only when there are any: photos that have their new name or place while their
//                         .xmp files are still where they were: [{photo, photoFolder, ratings [names], folder, path}], at most kMaxApart;
//                         apartNotListed counts the others. `path` is the first .xmp file, for showInFolder
//   operationsNotListed
//   restored              [{name, path}], at most journal::kMaxBackupFindings, and fewer when the check found much else
//   restoredNotListed
//   kept                  how many things are kept now that may be about a lost file, whether listed or not
//   unclear               how many operations have an unclear result and nothing that is kept: the rows of `unclear` below
//   versions              how many earlier versions of files whose change went through
//   kind is "trash", "copy", "move", "rename", "folder" or "sidecar"; empty when the record no longer says
//
// kept: what is still kept now, one row each. First everything that may be about a lost file, all of it up to kMaxKept, but at least one row
// of each operation; then, as far as
// kMaxRows leaves room, earlier versions of files whose change went through. What isn't listed is counted: filesNotListed of the first
// kind, versionsNotListed of the second.
//   operation   opaque text for the calls below
//   index       item in it
//   type        "file"    a file on the person's disk under another name
//               "partial" a copy that didn't get its name; it may be all that is left of the file
//               "copy"    a copy of earlier content inside the journal
//               "record"  a record that may point to a file, but can't be read whole, or whose drive is away
//   state       "file": "free" (can be put back) | "occupied" (another file has its name) | "changed" (not the file that was recorded)
//                       | "damaged" (the record is) | "later" (the next check looks at it)
//               "partial": "" | "damaged"
//               "copy": "open" (its file has no clear result, so this may be the last copy) | "done"
//               "record": "damaged" | "away" (a drive or folder isn't connected, has another number, or can't be read; path says where,
//                       and there may be other places) | "busy" (another window looks at it, the record is in use, or the journal's folder can't be
//                       read or written now)
//   kind        of a record, as above
//   seen        it was announced and shown, or the person doesn't want to see it again
//   mark        for dontShowAgain; empty for a "done" copy, which is never announced
//   name        of the photo or sidecar it belongs to; empty when the record no longer says
//   path        where the file is now; empty for a copy
//   original    its full original path; may be empty
//   canPutBack, canTrash, canSaveCopy
//   copies      how many copies Discard would remove with the record: all of the operation. -1: not known now, so don't offer Discard
//   openCopies  how many of them are of files without a clear result, listed or not. Above zero, the question must say that such a copy may
//               be the last one. When part of the record is lost, all of them count
//   temporaries of the operation, for the question before Discard: how many files without a clear result were recorded with a temporary
//               name. 0, 1, or 2 for several. -1: not known, so the question must not say that the files stay as they are
//   temporary   the path of the first of them, when there is one
//   otherDrive  of an "away" row: a drive is at that place, but another one, or the same one with another number since it was connected
//               again. No later check can look there until the drive is back as it was, so don't promise one
//   folder      of an earlier version of an XMP sidecar whose own name has a file: the folder of both. Such rows can go together, with
//               moveAllToTrash. Empty for everything else, which is for one decision at a time
//   driveError  with `folder`: the drive reported an error for this folder since the program started. What is in it doesn't count as
//               saved until the next start, so nothing there goes together
class RestartReport : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY keptChanged)
    // "unchecked" | "ready" | "partly": checked, but something couldn't be read just now, so the lists may leave something out. It looks again by
    // itself, without `busy` | "unavailable": the journal's folder can't be used
    Q_PROPERTY(QVariantList kept READ kept NOTIFY keptChanged)
    Q_PROPERTY(int filesNotListed READ filesNotListed NOTIFY keptChanged)
    Q_PROPERTY(int versionsNotListed READ versionsNotListed NOTIFY keptChanged)
    // Interrupted operations whose result stayed unclear and of which nothing is found now. Their records take up room, and only a person
    // can let go of them, with discard: a file they name may only have moved, with its folder. Rows of type "unclear": operation, kind,
    // name, seen and original as above, and path, the name such a file had, empty when there was none.
    // copies, openCopies, temporaries and temporary are as above. state is "later" when the check couldn't settle it yet.
    Q_PROPERTY(QVariantList unclear READ unclear NOTIFY keptChanged)
    Q_PROPERTY(bool empty READ empty NOTIFY keptChanged)        // nothing in `kept` and `unclear`, without making a copy of them
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    // While moveAllToTrash runs: how many files it was asked for and how many it is through with, moved or not. Zero otherwise.
    Q_PROPERTY(int movingTotal READ movingTotal NOTIFY movingChanged)
    Q_PROPERTY(int movingDone READ movingDone NOTIFY movingChanged)
    Q_PROPERTY(bool movingStops READ movingStops NOTIFY movingChanged)      // it was asked to stop, and still has one file to end
public:
    static constexpr int kMaxRows = 500;
    static constexpr int kMaxKept = 10000;
    static constexpr int kTrashTries = 3;                       // of a folder that the trash refuses, before the folder's last one decides
    static constexpr int kMaxOperations = 50;
    static constexpr int kMaxApart = 5;
    explicit RestartReport(QObject* parent = nullptr);
    // Doesn't wait for a drive that no longer answers: the worker is left behind then, with all it uses.
    ~RestartReport() override;

    // `trash` serves Move to Trash; null uses the platform's.
    void install(const QString& directory, std::shared_ptr<TrashBackend> trash = nullptr);

    QString state() const;
    QVariantList kept() const;
    int filesNotListed() const;
    int versionsNotListed() const;
    QVariantList unclear() const;
    bool empty() const;
    bool busy() const;
    int movingTotal() const;
    int movingDone() const;
    bool movingStops() const;

    Q_INVOKABLE void check();
    Q_INVOKABLE void refresh();                                 // only looks again at what is kept
    Q_INVOKABLE void announcementShown();
    // Each answers with finished(id, result); 0, and no answer, while another one runs or for an operation that can't exist.
    // result: action, ok, code ("ok", "busy", "unwritable", "conflict", "damaged", "full", "cancelled", "unavailable", "unconfirmed", or a closer word below), detail.
    // `kept` is up to date when it comes.
    // `path` and `state` are the row's. When they no longer fit, nothing is done and the code is "changed".
    // Put back answers "unconfirmed" when the file has its own name again, but the drive reported an error or the other name is still there. It
    // stays in the list, and the next start looks at it again.
    // Move to Trash makes the same checks as Delete. It answers "notTrashed" when the file stays where it is: "reason" is then "pathTooLong",
    // "pathInsideTooLong", "link", "unsupportedPath" or "notChecked", or it is missing, for example because the drive has no trash.
    Q_INVOKABLE quint64 putBack(const QString& operation, int index, const QString& path, const QString& state);
    Q_INVOKABLE quint64 moveToTrash(const QString& operation, int index, const QString& path, const QString& state);
    // The rows with these marks, one after the other, with the checks of moveToTrash right before each. More is asked of a file that goes with
    // others: its record and its row say that it is such an earlier version (`folder`), the sidecar can be read and is whole as far as its
    // bytes tell, and the file is exactly what the journal has a copy of. What isn't certain stays.
    // result: moved, notTried (after stopMoving), and stayed [{mark, code, reason}]. ok only if all were moved. The codes of a file are those
    // of moveToTrash, or "stays" with the reason "driveError", "noSidecar" or "otherContent". When the journal's
    // record of a change is in use, its files get a second turn at the end; a file that another program has open doesn't.
    // "noTrash": the trash took neither the first kTrashTries files of this folder nor its last one and gave no reason, so the others there
    // weren't tried.
    // A file that is gone by then counts as stayed, but its row is no longer in `kept`.
    Q_INVOKABLE quint64 moveAllToTrash(const QStringList& marks);
    Q_INVOKABLE void stopMoving();                              // after the file that it is at. The answer comes as usual
    // Marks a row (by its `mark`) as seen, and nothing else: it stays in the list, and its record stays too. For a drive that isn't
    // connected, where discard refuses. When the drive is back, what is found there is announced. "changed" when the row no longer fits.
    Q_INVOKABLE quint64 dontShowAgain(const QString& mark);
    // Codes: "taken" (a file has the name), "name" (Windows can't keep it apart from another), "folder" (the journal's own), "gone" (the
    // kept copy is). Also "path", and "verified": false when the copy was saved but isn't, or can't be shown to be, what was recorded.
    Q_INVOKABLE quint64 saveCopy(const QString& operation, int index, const QUrl& target);
    // Permanent, so only after a confirmation. `copies` and `openCopies` are the numbers that the question named, from the row. When one of
    // them is another by now, or the operation is gone, the code is "changed" and nothing is removed. `acceptUnreadable` only after the second one that the contract asks for, which is due when
    // "refused" is "unreadable". For "found" there is none: "found" lists files that only this record points to. Nor for "away": the
    // path in "found" can't be checked right now. Don't promise that it works later: a deleted folder can look like that too.
    // "otherDrive" is true when the drive there has another number, as in the row.
    Q_INVOKABLE quint64 discard(const QString& operation, int copies, int openCopies, bool acceptUnreadable);
    // Shows a row's file in the system's file manager, and answers with shown(id, opened): never before this returns, and as late as its drive
    // does. It doesn't count as `busy`, and the calls above work meanwhile. When a newer request takes its place, no answer comes.
    Q_INVOKABLE quint64 showInFolder(const QString& path);
    Q_INVOKABLE QUrl folderUrl(const QString& path) const;
    // A name beside the original: `pattern`, such as "%1 (kept copy)", with its extension; `fallback` in the home folder without an original.
    Q_INVOKABLE QUrl suggestedCopy(const QString& original, const QString& pattern, const QString& fallback) const;
    // Test-only: how many jobs of any service haven't ended, also of one that is gone.
    static inline std::atomic<int> jobsForTesting{0};
    static inline std::atomic<int> inUseWaitMs{500};            // before the second turn of what was in use
    static inline int maxKept{kMaxKept};
    static inline int lookAgainMs{5000};                        // twice as long each time, up to twelve times this. Tests shorten it
signals:
    void keptChanged();
    void busyChanged();
    void movingChanged();
    void announced(const QVariantMap& report);
    void finished(quint64 id, const QVariantMap& result);
    void shown(quint64 id, bool opened);
    // A change couldn't be recorded, because too many earlier ones are still open. Each time that a service hears it.
    void journalFull();
private:
    struct Private;
    std::unique_ptr<Private> d;
};
}
