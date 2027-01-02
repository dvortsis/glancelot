#pragma once
// MARKS-AT-FORCED-EXIT: marks that couldn't be written before the app had to close. They are kept in a file of their own in the settings
// folder, beside the recovery record, and the next start offers to save them. Marks that wait longer than a moment are written there too. CullingController decides when; this has the file, and the
// question whether such a mark may still be written. No GUI thread code: everything here reads or writes files.
//
// Each window that keeps marks has one file, marks-to-save-<number>.json, and holds the lock beside it for as long as it runs. The
// system gives the lock back when a window ends in whatever way, and the next start takes over what is left. Marks that fail are in it at
// once, so that another window that saves an older kept mark of the same photo sees them. The file is written as a
// whole or not at all, and it is never in an export of the settings or in a report, because it names photos.
#include "glancelot/file_operations.hpp" // SeenFile
#include "sidecar_service.hpp"
#include <QByteArray>
#include <QHash>
#include <QString>
#include <QStringList>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <stop_token>
#include <vector>

class FileLock;

namespace glancelot::kept_marks {
inline constexpr std::size_t kMost = 100000;        // marks in one file. The newest ones stay, and the offer says how many had no room
inline constexpr qint64 kLateMs = 5000;             // a mark that is saved later than this after its key counts as late, see Store::noteLate()
inline constexpr int kNoRating = -2;                // Before::inside: the photo has been read, and there is no rating in it

// What a photo's sidecars say, and the photo itself. Nothing where that isn't known for certain. `stars` are also those that a rejection
// hides.
struct Before {
    std::optional<int> stars{};
    std::optional<xmp::Flag> flag{};
    std::optional<QString> label{};
    std::optional<int> inside{};                    // the rating inside the photo itself: -1 to 5, or kNoRating
    bool operator==(const Before&) const = default;
};
struct Mark {
    QString photo;
    xmp::Edit edit{};                               // only what was asked for
    qint64 at{};                                    // when it was given, in ms since 1970. Never earlier than a mark given before it
    SeenFile seen{};                                // which file the person saw under this name
    Before before{};                                // when the mark was given, and since then only what this app itself has made of it
    qint64 clock{};                                 // how far the clock was ahead of the time since the system's start, in ms
};
struct Found {
    std::vector<Mark> marks{};                      // in the order in which they were given, by `at`
    int left{};                                     // for which there was no room
    QStringList damaged{};                          // what files that can't be used are called now
    bool waiting{};                                 // some were on their way to their sidecars when the file was written, so those can be saved by now
};

// The last mark that a person gave a photo wins. What `newer` leaves of an older edit: stars, flag and label each stand for themselves, but
// stars end a rejection, and stars from before a rejection would end that.
xmp::Edit leftOf(xmp::Edit older, const xmp::Edit& newer);
// Whether `later` was certainly given after `earlier`, or at the same time. Two windows have only the clock in common, and it can have been
// set back between the two: then it says nothing unless more time than that lies between them.
bool isAfter(const Mark& later, const Mark& earlier);
// The same for kept marks: takes out what this mark ends, and what isn't newer than `at`. For the same photo only, and not for the same name.
// Without asking the drive, so it can be said at the key: where only the drive could tell, and check() may find the same photo, it ends them.
// So it does for a row that is known only from the listing, which has no file number, when the photo has been changed since.
bool endOlder(std::vector<Mark>& kept, const QHash<QString, SeenFile>& photos, const xmp::Edit& newer, qint64 at); // by keyFor(). True if it took anything

QByteArray encode(const Found& kept);
// Nothing if it isn't exactly what encode() writes, or if it names something that can't be a photo's full path. `newer`: a later version
// of the app has written it, so it is left alone.
std::optional<Found> decode(const QByteArray& bytes, bool* newer = nullptr);

// One thread at a time.
class Store {
public:
    explicit Store(QString folder);
    ~Store();
    Store(const Store&) = delete;
    Store& operator=(const Store&) = delete;
    // What windows that are closed now have left. They are this one's from now on.
    Found load();
    const Found& found() const { return loaded_; }
    // Keeps these: what was kept before and is still to be answered (null for all that load() found), and then `now`. With nothing to keep,
    // the file goes. False if the drive refused. Then the file has what it had, or nobody knows which of the two it has after a power cut.
    // `waiting`: as in Found, for `now`.
    bool save(const Found* before, const std::vector<Mark>& now, bool waiting = false);
    // What the files of other windows say now: those that are open, and those that have closed since load(). Nothing if one can't be read,
    // because it may have a newer mark. One of a later version is left out, or nothing could be saved as long as it is there.
    std::optional<std::vector<Mark>> others() const;
    // A mark was saved long after its key. Another window can have given a newer one meanwhile that it couldn't save, and then what the
    // sidecar says since is no newer mark. So the time is noted for all windows, and check() takes none that is from before it for overruled.
    void noteLate(qint64 at);
    qint64 lastLate() const;                        // -1: never. Any thread
private:
    std::vector<int> numbers() const;               // of all files that are there
    QString pathOf(int number) const;
    std::unique_ptr<FileLock> lockOf(int number) const;
    const QString folder_;
    std::map<int, std::unique_ptr<FileLock>> mine_; // files that this window answers for. All but the first go when that one has everything
    Found loaded_;
};

enum class Verdict {
    Write,
    Saved,     // the sidecar says so already
    Overruled, // the sidecar has been changed since, and that counts. Only if that is certain
    Unsure,    // nobody can tell whether something newer is there. Nothing is written then
    Another,   // the name belongs to another photo now, or nobody can tell
    Gone,      // the photo isn't there, and its folder is
    Later,     // the folder or a sidecar can't be read now
};
struct Checked {
    Mark mark;                                      // with Write, its edit has only what may still be written
    Verdict verdict{};
    bool partly{};                                  // some of it is overruled
    xmp::Edit unsure{};                             // and this much is unsure, so it stays kept
};
struct Answer {
    std::vector<Checked> marks{};                   // in the order of the question
    std::vector<sidecar::PhotoMarks> said{};        // what the sidecars of those photos say now
};
// The rating inside a photo as it is now, as in Before. Nothing if that can't be told. Asked only for photos that aren't as they were seen.
using Inside = std::function<std::optional<int>(const QString& photo, std::stop_token stop)>;
// Looks at the photos and their sidecars. `stemOf` gives the same text for photos that can share a sidecar. `late` is Store::lastLate(),
// asked when all sidecars have been read: one that was written during that time has its note then.
// A program can write a mark into the photo itself. So a photo that was changed since must have the rating inside that it had, and for a
// label or a pick, which nobody here reads inside, any change is a doubt.
Answer check(const std::vector<Mark>& marks, const SidecarService::Reader& read, const Inside& inside, const std::function<QString(const QString&)>& stemOf, const std::function<qint64()>& late,
             std::stop_token stop);
// What isn't saved yet, for an answer about `marks`. Marks that can share a sidecar stay together until all of them are saved: without the
// newer one, an older one would seem to be the last.
std::vector<Mark> withoutSaved(const std::vector<Mark>& marks, const Answer& answer, const std::function<QString(const QString&)>& stemOf);
// Test-only: on the thread that saves, before each save, and when a new file is written and doesn't have its name yet. Set them while no
// store is there.
inline std::function<void()> beforeSaveForTesting{};
inline std::function<void()> beforeNameForTesting{};
}
