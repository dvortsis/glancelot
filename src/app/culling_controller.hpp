#pragma once
// C2A: rating and sorting photos (META-05). It says which photo a key marks, what the grid and the canvas show, which photo comes next
// and how far the folder is. SidecarService does the writing; no file is touched on the GUI thread.
#include "mark_filter.hpp"
#include "glancelot/seen_files.hpp"
#include "sidecar_service.hpp"
#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace glancelot {
// GUI thread. QML reaches it as `viewer.culling`.
class CullingController final : public QObject {
    Q_OBJECT
    // Changes with every mark that is shown. Bindings that call marksOf() read it to be evaluated again.
    Q_PROPERTY(int revision READ revision NOTIFY marksChanged)
    // The marks of the photo on the canvas, as marksOf() gives them, with "path" and "name". Empty when no photo is there.
    Q_PROPERTY(QVariantMap shown READ shown NOTIFY shownChanged)
    // Keyboard advance: after a mark, go to the next photo. Saved; off until the user turns it on.
    Q_PROPERTY(bool advance READ advance WRITE setAdvance NOTIFY advanceChanged)
    // How many photos of the folder have stars, a pick or a rejection. Known once culling has begun in the folder and its sidecars have
    // been read. `counting`: the ratings inside the photos are still being read, so `reviewed` can grow.
    Q_PROPERTY(bool progressKnown READ progressKnown NOTIFY progressChanged)
    Q_PROPERTY(bool counting READ counting NOTIFY progressChanged)
    Q_PROPERTY(int reviewed READ reviewed NOTIFY progressChanged)
    Q_PROPERTY(int total READ total NOTIFY progressChanged)
    // Marks are still being written, or a failure of them isn't told yet. For closing the window.
    Q_PROPERTY(bool saving READ saving NOTIFY savingChanged)
    Q_PROPERTY(int unsaved READ unsaved NOTIFY unsavedChanged)              // the photos of those marks
    // Nothing has been finished for a minute, not even a portion of a large selection: the drive is very slow, or gone.
    Q_PROPERTY(bool stalled READ stalled NOTIFY stalledChanged)
    // MARKS-AT-FORCED-EXIT: whether the marks that aren't saved yet are kept on the disk, for the next start.
    Q_PROPERTY(bool unsavedKept READ unsavedKept NOTIFY unsavedChanged)
    // Marks that an earlier run kept, and that nobody has decided about; a text that says so; and the names of files with such marks that are
    // damaged and were set aside in the settings folder.
    Q_PROPERTY(bool keptOffered READ keptOffered NOTIFY keptChanged)
    Q_PROPERTY(QString keptText READ keptText NOTIFY keptChanged)           // while there is an offer
    Q_PROPERTY(bool keptOne READ keptOne NOTIFY keptChanged)                // it is about a single mark
    Q_PROPERTY(QString keptDamaged READ keptDamaged NOTIFY keptChanged)
    // C2B: which photos of the folder show: "" for all, "tagged", "picked", "rejected", "unmarked" (no stars, pick or rejection, which the
    // texts call unreviewed), or "stars-1" to "stars-5" for at least so many. One at a time, so that "the rejected photos" are never others
    // too. It ends with the folder, unless the name filter's pin keeps it (NAV-05).
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged)
    Q_PROPERTY(bool filling READ filling NOTIFY passChanged)                 // marks of the folder are still being read, so more may come
    // Photos that such a filter leaves out because nobody can say: their marks contradict each other, or can't be read.
    Q_PROPERTY(int unclear READ unclear NOTIFY passChanged)
    Q_PROPERTY(int tagged READ tagged NOTIFY marksChanged)                   // in all folders
public:
    // What it needs to know of the viewer.
    struct Viewer {
        std::function<QString()> shown;     // the file whose picture is on the canvas, or the one that couldn't be opened; else empty
        std::function<QString()> current;   // the photo that next and previous start from
        std::function<bool()> settled;      // no step is under way
        std::function<void()> next;         // to the next photo
        std::function<QString()> folder;
        std::function<const std::vector<std::filesystem::path>&()> files; // of the folder, in the order of next and previous
        std::function<bool(const QString& name)> passes;                  // the name filter
        std::function<quint64()> goesOn{}; // the person wants to go on from the photo on the canvas; gives the number of the newest move
        std::function<quint64()> newest{}; // that number now: another one means that they have gone somewhere else since
        // Why a search can't start yet, for the person: the files above aren't those of the place that they are at. Empty if it can. With
        // `canvas` it starts from the photo there, and not from the grid's cursor. Then a folder that is asked for is overtaken all the same.
        std::function<QString(bool canvas)> searchWaits{};
        // C3: the photos that are on screen together, the shown one among them, while photos are compared; else none. Their marks are known
        // and stay so, wherever the photos are.
        std::function<QStringList()> together{};
        std::function<bool()> filterStays{};                              // C2B: the pin, which keeps a filter in the next folder
    };
    CullingController(SidecarService& service, Viewer viewer, QObject* parent = nullptr);
    ~CullingController() override;

    int revision() const;
    QVariantMap shown() const;
    bool advance() const; void setAdvance(bool on);
    bool progressKnown() const; bool counting() const; int reviewed() const; int total() const;
    bool saving() const; int unsaved() const; bool stalled() const;
    QString filter() const; void setFilter(const QString& filter);
    bool filling() const; int unclear() const; int tagged() const;
    // What the filter shows now. Null without one.
    MarkPassPtr pass() const;
    // The filter's name for the user: "Rejected". Every place that names it takes this.
    Q_INVOKABLE QString filterName(const QString& filter) const;
    // A photo that is marked here stays in the grid, also when it doesn't match any more, until the person goes on: to another photo on the
    // canvas, or with this to another item in the grid. Nothing moves before the next frame.
    Q_INVOKABLE void wentOn(const QString& path);
    // Tags go with what the app has moved or renamed, folders as well. With nothing in `to`, the files are gone, and so are their tags.
    void filesMoved(const QStringList& from, const QStringList& to);
    Q_INVOKABLE void clearTags();
    // For whoever is about to move, rename, copy or delete these files, which may be folders. Marks that still have to be written go first,
    // so that a plan sees every sidecar. With a filter, what these photos have is then read from the files again, and only those that match
    // now are left. 0: there is nothing to wait for and nothing to read, so go on. Else marksSettled() brings the answer, with that number.
    // Rejected photos that have stars too, or whose stars can't be read (OwnStars::Unreadable), are left out unless `withStars`. Those of a
    // format in which nobody looks for stars are taken, and the answer names them in `notSearched`. A photo whose last stars or flag were
    // lost stays too, until the notice about that is closed or a later mark makes up for it: the files don't say what the person wants.
    Q_INVOKABLE int settle(const QStringList& paths, const QString& filter, bool withStars);
    // While these files are being moved, renamed or deleted, they take no mark: it would end up beside a photo that isn't there any more.
    // Each owner has one list, and an empty one ends it.
    Q_INVOKABLE void reserve(const QString& owner, const QStringList& paths);
    // `chosen` without the photos that share their name with a photo in `taken` that isn't chosen itself, such as the RAW file of a
    // rejected JPEG. By the names alone, so `taken` may have photos that no list has shown yet.
    Q_INVOKABLE QStringList withoutOtherHalves(const QStringList& chosen, const QStringList& taken) const;

    // "tagged" (bool). "conflicting" (bool): the saved marks contradict each other. Those that do don't show.
    // "picked" and "rejected" (bool); "label" (its name for the user, or ""), "labelInitial" and "labelId" ("red" and so on, "custom", or
    // ""); and "rating" (-1 to 5) when it is known here. Without it, what the grid's rating role says still holds; with "onlyInside", no
    // sidecar or mark has a say in it, and a rating that the grid has read itself is as good and may be newer. "noneInSidecars": they have been read, and none has a
    // say in the rating, so the one inside the photo counts, and not what the grid had from a sidecar before. "rejectionEnds": a mark is
    // waiting that ends a rejection, so a -1 that the grid has read counts no more. No file access.
    Q_INVOKABLE QVariantMap marksOf(const QString& path) const;
    // The commands of the block "C2A" in the registry, except next-unreviewed, and toggle-tag (C2B): a tag is a mark for as long as the app
    // runs. It is in no file.
    Q_INVOKABLE bool isMark(const QString& command) const;
    // Whether the key press that is being handled mustn't run a shortcut: the same physical key was down already. When Ctrl or Shift goes
    // up before the key it was held with, Windows repeats that key alone, and Qt calls it a new press. Without this, Ctrl+1 could give a
    // star, and so could "!" after it held the view at 1:1, once the hold had ended in another way than by the release.
    Q_INVOKABLE bool isLeftover() const;
    // Marks these photos. A label or a tag that all of them have is taken away. 0: nothing was marked. 1: they are marked. 2: they are, and keyboard
    // advance goes on from here: it is on, and the mark added something.
    Q_INVOKABLE int mark(const QString& command, const QStringList& photos);
    // Marks the photo on the canvas. With `mayAdvance` and keyboard advance on, the next photo opens, unless a step from this photo is
    // under way already: a second key before the next picture shows corrects the mark and skips nothing.
    Q_INVOKABLE bool markShown(const QString& command, bool mayAdvance = true);
    // Looks for the first photo after `from` without stars, pick or rejection. The answer is unreviewedFound() or noneUnreviewed(); it
    // waits for photos whose marks aren't known yet, and doesn't come when the user moves on first. An empty `from` is the beginning.
    // `opens`: the photo that is found opens on the canvas, so this is a move of the person like next: a folder that is still waited for
    // isn't any more, and what they go to afterwards isn't left for the answer.
    // While the tab is still on its way, or the folder of the photo isn't listed yet, it looks for nothing and says so.
    Q_INVOKABLE void findUnreviewed(const QString& from, bool opens = false);

    // One text about everything that told() has said about the same thing since this id. What it said before is forgotten.
    Q_INVOKABLE QString toldSince(int id);

    // For the owner: the viewer's state changed; the folder changed on disk; these sidecars did; the settings were replaced.
    void follow();
    void folderChanged();
    void sidecarsChanged(const QStringList& sidecars);
    // The watcher has looked at the folder for the first time. Of a sidecar that came after the marks' listing and before that look it
    // never tells, so the photos that are still to be read get a new listing.
    void watchBegan();
    void loadSettings();
    // Asks the service's reader for the rating of every photo whose keys are read (metadata_keys.hpp). Where the sidecar can't be read at
    // that moment, as while another program saves it, it is asked for again, and ratingsStale() follows.
    void installOverlay();
    // The system asks whether the session may end. True: no, marks are still being written. Windows then shows why, and the person waits,
    // goes on anyway, or stays; the app can be used all the while. It never closes itself afterwards, because Windows doesn't tell
    // reliably whether the person chose to stay. A second question is answered like the first. If marks fail after a no, the answer stays
    // no, until the person has closed the notice about them or they are made up for.
    Q_INVOKABLE bool holdSessionEnd();
    // MARKS-AT-FORCED-EXIT. Without the first one, nothing is kept and nothing offered. Marks that fail go to a file in this folder, where
    // other windows see them, and so do all open ones once a mark has waited for a second. When the app closes, all marks that aren't saved
    // are in it before the last writes begin. What is saved is taken out again. It reads what is there at once.
    void keepIn(const QString& folder);
    void setSeen(std::function<SeenFiles()> seen);  // which files the person sees now, by path; asked at each mark
    Q_INVOKABLE void keepUnsaved();                 // now, and not only when the app closes
    // Saves the marks that an earlier run kept. The last mark that a photo got wins, so one is left out if its sidecar has been changed since.
    // One stays kept if nobody can tell that, as when the photo itself was changed or another window has an unsaved mark, or if its photo isn't
    // there, may be another one, or can't be read. notice() says so. And a mark that is given in this run ends the older kept one of its photo
    // at once.
    Q_INVOKABLE void saveKept();
    Q_INVOKABLE void discardKept();                 // for good
    bool unsavedKept() const; bool keptOffered() const; QString keptText() const; bool keptOne() const; QString keptDamaged() const;
    // For the notices of told(). Whether marks are still lost that were told of with this id or later, and not closed; and the person has
    // closed the notice, up to this id.
    Q_INVOKABLE bool stillLost(int id) const;
    Q_INVOKABLE void noticeClosed(int id);
    void setStalledAfterForTesting(int ms);
    // Portions of a large selection: the first one, the fewest and the most photos, and how long one should take. `mostHeld`: the photos
    // that wait here; a single command is always taken.
    struct Pace { int first{20}, least{10}, most{200}, ms{10000}, mostHeld{100000}; };
    void setPaceForTesting(const Pace& pace); // before the first mark
protected:
    bool eventFilter(QObject* watched, QEvent* event) override; // of the application: which keys are down
signals:
    void marksChanged();
    void shownChanged();
    void advanceChanged();
    void progressChanged();
    void filterChanged();
    // "paths", and how many were left out: "stars", "conflicting" (the marks contradict each other), "unread", "unsaved"
    // (the last mark was lost), "others" (they don't match).
    void marksSettled(int id, const QVariantMap& now);
    void passChanged();                 // at most a few times a second while the folder is read
    void savingChanged();               // when it ends: after notice() of a failure
    void unsavedChanged();
    void stalledChanged();
    void keptChanged();
    void ratingsStale();                // some rows of the grid need their rating read again
    // Something was marked: "3 stars", the first photo and how many there are.
    void marked(const QString& text, const QString& path, int count);
    void unreviewedFound(const QString& path, const QString& from);
    void noneUnreviewed(const QString& text);
    void notice(const QString& text, bool alert, bool keep = false);
    // `about`: "lost", marks that were taken back because they couldn't be saved; or "kept over" and "kept unchecked", marks that are
    // saved, with another program's or the earlier sidecar kept beside them; or "no stars", marks that are saved with 0 stars because a
    // file couldn't be read. It stays until the user closes it, and a later one about the same joins it: toldSince(the id of the first
    // that still shows) is what stands there then.
    void told(int id, const QString& text, const QString& about);
    // Some marks that told() called "lost" have been made up for by later ones: toldSince() says what is left, or nothing.
    void lostChanged();
private:
    struct Private;
    std::unique_ptr<Private> d;
};
}
