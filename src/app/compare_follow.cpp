#include "compare_follow.hpp"
#include <QFileInfo>
#include <QSet>

namespace glancelot::compare_follow {
using fs_watch::Entry;
using fs_watch::Revision;
using fs_watch::Snapshot;
using fs_watch::key;
namespace {
constexpr int kOlderListings = 2;   // that can be on their way when the app renames a file: one waits, one is being made

const Entry* entryOf(const Snapshot* listing, const QString& name) {
    if (!listing) return nullptr;
    const auto at = listing->entries.constFind(name);
    return at == listing->entries.cend() || !at->revision.known ? nullptr : &*at;
}
bool sameContents(const Revision& a, const Revision& b) { return a.size == b.size && a.modified == b.modified; }
// The same file, whatever it is called. Linux uses a number again for a new file, so there the creation time has to be the same. NTFS
// doesn't, but the time can change. FAT has no time of change, and its number is only a place in the folder.
bool isFile(const Revision& a, const Revision& b, bool bornTravels) {
    return a.known && b.known && a.volume == b.volume && a.object == b.object
        && (a.born == b.born || (bornTravels && a.object && a.changed && b.changed && sameContents(a, b)));
}
// The file that the picture was read from, or that is to be read. Unknown if no listing says so.
Revision fileOf(const Pane& pane, const Snapshot* before, const Snapshot& after, const Entry* was, const Entry* now) {
    if (pane.file.known) return pane.file;
    if (pane.shown && isProven(pane.contents)) {
        const auto read = key(pane.readAs);
        for (const auto* one : {entryOf(before, read), was, now, entryOf(&after, read)}) if (one && wasReadFrom(pane.contents, one->revision)) return one->revision;
        return {};
    }
    return was && (!pane.shown || (now && was->revision == now->revision)) ? was->revision : Revision{};
}
}

std::vector<Answer> follow(const std::vector<Pane>& panes, const Snapshot* before, const Snapshot& after, bool bornTravels) {
    struct Look {
        Revision mine;
        const Entry *was{}, *now{};          // what the pane's name meant, and means now
        const Entry* found{};                // what its file is called now
        bool unplaced{};                     // the picture is of a file that no listing has
    };
    std::vector<Look> looks(panes.size());
    std::vector<Answer> answers(panes.size());
    const auto folder = key(after.directory);
    bool search = false;
    for (std::size_t i = 0; i < panes.size(); ++i) {
        const auto& pane = panes[i];
        auto& look = looks[i];
        static_cast<PaneFile&>(answers[i]) = pane;
        answers[i].contents = pane.contents;
        if (key(QFileInfo(pane.path).path()) != folder) continue;
        look.was = entryOf(before, key(pane.path));
        look.now = entryOf(&after, key(pane.path));
        look.mine = fileOf(pane, before, after, look.was, look.now);
        look.unplaced = pane.shown && isProven(pane.contents) && !look.mine.known;
        if (!look.mine.known) continue;
        if (!pane.lost && look.now && isFile(look.now->revision, look.mine, bornTravels) && sameContents(look.now->revision, look.mine)) look.found = look.now;
        else search = true;
    }
    if (search)
        for (const auto& entry : after.entries)
            for (auto& look : looks) if (!look.found && isFile(entry.revision, look.mine, bornTravels) && !entry.revision.identity().isEmpty()) look.found = &entry;

    // In a listing that isn't complete, a folder with very many files for example, only what is there says something.
    QSet<QString> taken;                     // names of files that have a pane
    for (std::size_t i = 0; i < panes.size(); ++i) {
        const auto& pane = panes[i];
        auto& look = looks[i];
        auto& answer = answers[i];
        if (look.found && key(look.found->path) == key(pane.readAs) && key(pane.path) != key(pane.readAs) && pane.older < kOlderListings) {
            ++answer.older;                  // the app has renamed it since this listing was made, and one of the next has the new name
            look.found = nullptr;
        } else if (look.found) {
            const bool same = sameContents(look.found->revision, look.mine);
            if (!same || pane.lost || look.found != look.now) answer.what = same && pane.shown ? Answer::Follow : Answer::Read;
            taken.insert(key(look.found->path));
        } else if (look.mine.known || (look.was && !look.now)) {
            if (look.now) answer.what = Answer::Read;
            else if (after.complete) answer.what = Answer::Lose;
        } else if (look.unplaced && !pane.readAgain && (look.now || (!before && after.complete))) {
            answer.what = Answer::Read;      // once, or a drive whose answers never agree would be read for ever
        } else if (look.now && (pane.shown || pane.failed)) {
            const bool changed = look.was ? look.was->revision != look.now->revision : before && (before->complete || pane.failed);
            if (changed) answer.what = Answer::Read;
        }
    }
    for (std::size_t i = 0; i < panes.size(); ++i) {
        const auto& pane = panes[i];
        const auto& look = looks[i];
        auto& answer = answers[i];
        PaneFile& file = answer;
        // Its name belongs to the photo of another pane now.
        if (answer.what == Answer::Read && !look.found && look.now && taken.contains(key(look.now->path))) answer.what = Answer::Lose;
        if (answer.what == Answer::Lose) {
            file = {pane.path, pane.path, look.mine, 0, true, false};
        } else if (answer.what == Answer::Read) {
            const auto* entry = look.found ? look.found : look.now;
            const auto path = entry ? entry->path : pane.path;
            file = {path, path, entry ? entry->revision : Revision{}, 0, false, look.unplaced};
        } else if (look.found && pane.shown) {
            const auto& called = look.found->path;
            const auto path = QFileInfo(called).fileName() != QFileInfo(pane.path).fileName() ? called : pane.path;   // also another spelling
            // A new name changes the proof, and nothing else. The detail of the photo has to match the new one.
            const auto token = isProven(pane.contents) && path != pane.readAs ? fs_watch::sourceToken(look.found->revision) : QString{};
            if (!token.isEmpty()) answer.contents = token + ':' + path;
            else if (answer.contents.endsWith(pane.path)) answer.contents.replace(answer.contents.size() - pane.path.size(), pane.path.size(), path);
            file = {path, path, look.found->revision, 0, false, false};
        } else if (pane.shown && look.mine.known) {
            file.file = look.mine;           // not in this listing; the next one may have another photo under its name
        }
    }
    return answers;
}
}
