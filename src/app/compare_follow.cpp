#include "compare_follow.hpp"
#include <QFileInfo>
#include <QSet>
#include <optional>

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
bool sameButNumber(Revision a, const Revision& b) { a.object = b.object; return a == b; }
// Some drives give their files other numbers at each look. Then everything that has stayed as it was has a number that no file had
// before. One that kept its number, or has the one of another file, and the numbers count.
bool numbersChange(const Snapshot* before, const Snapshot& after) {
    if (!before) return false;
    QSet<quint64> old;
    for (const auto& entry : before->entries) old.insert(entry.revision.object);
    bool any = false;
    for (auto entry = after.entries.cbegin(); entry != after.entries.cend(); ++entry) {
        const auto* was = entryOf(before, entry.key());
        if (!was || !sameButNumber(was->revision, entry->revision)) continue;
        if (old.contains(entry->revision.object)) return false;
        any = true;
    }
    return any;
}
// The file that the picture was read from, or that is to be read. Unknown if no listing says so. `stayed`: the name still means the same.
Revision fileOf(const Pane& pane, const Snapshot* before, const Snapshot& after, const Entry* was, const Entry* now, bool stayed) {
    if (pane.file.known) return pane.file;
    if (pane.shown && isProven(pane.contents)) {
        const auto read = key(pane.readAs);
        for (const auto* one : {entryOf(before, read), was, now, entryOf(&after, read)}) if (one && wasReadFrom(pane.contents, one->revision)) return one->revision;
        return {};
    }
    return was && (!pane.shown || stayed) ? was->revision : Revision{};
}
}

std::vector<Answer> follow(const std::vector<Pane>& panes, const Snapshot* before, const Snapshot& after, bool bornTravels) {
    struct Look {
        Revision mine;
        const Entry *was{}, *now{};          // what the pane's name meant, and means now
        const Entry* found{};                // what its file is called now
        bool stayed{};                       // and that is the same
        bool unplaced{};                     // the picture is of a file that no listing has
    };
    std::vector<Look> looks(panes.size());
    std::vector<Answer> answers(panes.size());
    const auto folder = key(after.directory);
    std::optional<bool> renumbered;
    const auto same = [&](const Revision& a, const Revision& b) {
        if (a == b) return true;
        if (!sameButNumber(a, b)) return false;
        if (!renumbered) renumbered = numbersChange(before, after);
        return *renumbered;
    };
    bool search = false;
    for (std::size_t i = 0; i < panes.size(); ++i) {
        const auto& pane = panes[i];
        auto& look = looks[i];
        static_cast<PaneFile&>(answers[i]) = pane;
        answers[i].contents = pane.contents;
        if (key(QFileInfo(pane.path).path()) != folder) continue;
        look.was = entryOf(before, key(pane.path));
        look.now = entryOf(&after, key(pane.path));
        look.stayed = look.was && look.now && same(look.was->revision, look.now->revision);
        look.mine = fileOf(pane, before, after, look.was, look.now, look.stayed);
        look.unplaced = pane.shown && isProven(pane.contents) && !look.mine.known;
        if (!look.mine.known) continue;
        const bool here = look.now && ((isFile(look.now->revision, look.mine, bornTravels) && sameContents(look.now->revision, look.mine)) || same(look.now->revision, look.mine));
        if (here && !pane.lost) look.found = look.now;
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
            const bool unchanged = sameContents(look.found->revision, look.mine);
            if (!unchanged || pane.lost || look.found != look.now) answer.what = unchanged && pane.shown ? Answer::Follow : Answer::Read;
            taken.insert(key(look.found->path));
        } else if (look.mine.known || (look.was && !look.now)) {
            if (look.now) answer.what = Answer::Read;
            else if (after.complete) answer.what = Answer::Lose;
        } else if (look.now && !pane.shown && !pane.failed) {
            // No listing had it when the worker was asked, so it can be opening an earlier one with that name. A proof will tell.
            if (pane.readAgain || fs_watch::sourceToken(look.now->revision).isEmpty()) answer.what = Answer::Read;
        } else if (pane.shown && (look.now ? !pane.readAgain && (look.unplaced || !before) : after.complete)) {
            answer.what = pane.readAgain ? Answer::Lose : Answer::Read;   // once, or a drive whose answers never agree would be read for ever
            answer.readAgain = true;
        } else if (look.now && (pane.shown || pane.failed) && before && !look.stayed) {
            answer.what = Answer::Read;
            answer.readAgain = look.unplaced;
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
            auto gone = look.mine;
            gone.known = true;               // if nobody knows which one it was, it's none of those that are there
            file = {pane.path, pane.path, gone, 0, true, false};
        } else if (answer.what == Answer::Read) {
            const auto* entry = look.found ? look.found : look.now;
            const auto path = entry ? entry->path : pane.path;
            file = {path, path, entry ? entry->revision : Revision{}, 0, false, !look.mine.known && answer.readAgain};
        } else if (look.found && pane.shown) {
            const auto& called = look.found->path;
            const auto path = QFileInfo(called).fileName() != QFileInfo(pane.path).fileName() ? called : pane.path;   // also another spelling
            // A new name changes the proof, and nothing else, and so does a new number. The detail of the photo has to match the new one.
            const auto token = isProven(pane.contents) && (path != pane.readAs || look.found->revision.object != look.mine.object) ? fs_watch::sourceToken(look.found->revision) : QString{};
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
