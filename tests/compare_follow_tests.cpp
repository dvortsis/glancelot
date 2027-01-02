// C3: the rules for compared photos when the folder has changed (src/app/compare_follow.hpp), with made-up listings. So the rules for
// Windows are tested on Linux too, and no file is touched. tests/compare_panes_tests.cpp has a few of them with real files.
#include <QtTest>
#include <QMap>
#include <QRegularExpression>
#include <algorithm>
#include <optional>
#include <random>
#include <set>
#include <utility>
#include "compare_follow.hpp"

using namespace glancelot::compare_follow;

namespace {
// A file as a row writes it: its name, its number, and after ~ whose creation time it has if not its own. Each ' is a change of its
// contents, & a second name somewhere else. "c:2~3" is called c, and is the file with the number 2.
struct Made { QString name; int number{}, born{}, version{}; bool linked{}; int size{100}; int id{}; };
Made made(const QString& text) {
    static const QRegularExpression form("^(\\w):(\\d+)(?:~(\\d+))?('*)(&?)$");
    const auto part = form.match(text);
    if (!part.hasMatch()) qFatal("%s", qPrintable("not a file: " + text));
    const int number = part.captured(2).toInt();
    return {part.captured(1), number, part.captured(3).isEmpty() ? number : part.captured(3).toInt(), int(part.captured(4).size()), !part.captured(5).isEmpty()};
}
QString text(const Made& file) {
    return QString("%1:%2~%3").arg(file.name).arg(file.number).arg(file.born) + QString(file.version, '\'') + (file.linked ? "&" : "");
}
QString pathOf(const QString& name) { return "/f/" + name; }
QString nameOf(const QString& path) { return path.section('/', -1); }
// "fat" is FAT on Windows: it keeps no time of change. On Linux ("vfat") that is the time of the contents, and here all files there
// have the same creation time too, as the photos of a burst can. A "share" doesn't number its files. "nobirth" is a Linux drive that
// keeps no creation times, and "changing" one that gives other numbers at each look. "ntfs" and "linux" are the usual ones.
fs_watch::Revision revisionOf(const Made& file, const QString& system) {
    fs_watch::Revision revision;
    revision.known = revision.regular = true;
    revision.volume = 1;
    revision.object = system == "share" ? 0 : file.number;
    revision.born = system == "nobirth" ? 0 : system == "vfat" ? 10 : 10 + file.born;
    revision.size = file.size;
    revision.modified = 1000 + file.version;
    if (system == "vfat") revision.changed = revision.modified;
    else if (system != "fat") revision.changed = quint64(file.name.at(0).unicode()) * 1000000000 + quint64(system == "changing" ? file.born : file.number) * 1000 + file.version;
    revision.links = file.linked ? 2 : 1;
    return revision;
}
// Whether a file there gets the creation time of the one whose name it takes.
bool bornTravels(const QString& system) { return system != "linux" && system != "nobirth" && system != "changing" && system != "vfat"; }
// Whether its numbers last (fs_watch::numbersLast).
bool numbersLast(const QString& system) { return system == "ntfs" || system == "linked" || system == "linux" || system == "nobirth"; }
// "..." at the end: the listing was cut off. "none": there is no listing yet.
std::optional<fs_watch::Snapshot> listing(const QString& text, const QString& system) {
    if (text == "none") return {};
    fs_watch::Snapshot all;
    all.directory = "/f";
    all.complete = !text.endsWith("...");
    all.numbersLast = numbersLast(system);
    for (const auto& one : text.split(' ', Qt::SkipEmptyParts)) {
        if (one == "...") continue;
        const auto file = made(one);
        all.entries.insert(fs_watch::key(pathOf(file.name)), {pathOf(file.name), revisionOf(file, system)});
    }
    return all;
}
std::optional<Made> fileIn(const QString& text, const QString& name) {
    for (const auto& one : text.split(' ', Qt::SkipEmptyParts)) if (one.startsWith(name + ':')) return made(one);
    return {};
}
QString contentsOf(const Made& file, const QString& path, const QString& system) {
    const auto token = fs_watch::sourceToken(revisionOf(file, system));
    return (token.isEmpty() ? QString("stamp:1") : token) + ':' + path;
}
// What CompareController does with an answer,
void carryOut(Pane& pane, const Answer& answer) {
    static_cast<PaneFile&>(pane) = answer;
    pane.contents = answer.contents;
    if (answer.what == Answer::Keep || answer.what == Answer::Follow) return;
    pane.contents.clear();
    pane.shown = false;
    pane.failed = answer.what == Answer::Lose;
}
// and with the worker's, which is empty if there was no file to read.
void deliver(Pane& pane, const QString& contents) {
    pane.contents = contents;
    pane.shown = !contents.isEmpty();
    pane.failed = !pane.shown;
    if (pane.shown) pane.file = fileRead(contents, pane.file);
}
bool sameName(const QString& a, const QString& b) { return fs_watch::key(a) == fs_watch::key(b); }

// A made-up folder with two to four of its photos compared. Other programs move, replace and save files, the app renames some, the
// watcher lists the folder, sometimes only a part of it, and the worker opens and delivers a photo when its turn comes. The same seed
// always gives the same story.
// A listing takes time: what happens between its making and its arrival isn't in it, so the panes are checked at the next one.
// Left out: a file that leaves its name and is back before a whole listing has shown that, which nobody can notice without a proof;
// and, without a proof, two photos with the same size and time. The table has those of them that can be told apart.
class Story {
public:
    Story(const QString& system, quint32 seed, QStringList* steps) : m_system(system), m_dice(seed), m_steps(steps) {}
    // What was wrong in the end or after a listing. Empty: nothing.
    QString tell(int length) {
        for (const char* name : {"a", "b", "c", "d"}) put(create(), name);
        const bool listed = below(4) > 0;
        if (listed) {
            look(below(4) > 0);
            m_seen = std::exchange(m_coming, {});
        }
        for (int i = below(3); i > 0; --i) change();
        const auto names = m_files.keys();
        const int count = std::min(2 + below(3), int(names.size()));
        for (int i = 0; i < count; ++i) m_panes.push_back({asked(names[i])});
        say("compared: " + names.mid(0, count).join(' '));
        for (int i = 0; i < length; ++i) {
            QString wrong;
            switch (below(10)) {
            case 0: case 1: case 2: change(); break;
            case 3: renameInTheApp(); break;
            case 4: case 5: case 6: work(m_panes[below(int(m_panes.size()))]); break;
            case 7: case 8: case 9:            // half of them arrive at once
                if (m_coming) { wrong = hear(); break; }
                look(below(3) > 0);
                if (below(2) == 0) wrong = hear();
                break;
            }
            if (!wrong.isEmpty()) return wrong;
        }
        // Nothing changes any more, so all is quiet and right soon.
        if (m_coming) {
            if (const auto wrong = hear(); !wrong.isEmpty()) return wrong;
        }
        for (int i = 0; i < 4; ++i) {
            for (auto& one : m_panes) while (!one.pane.shown && !one.pane.failed) work(one);
            look(true);
            if (const auto wrong = hear(); !wrong.isEmpty()) return wrong;
        }
        for (std::size_t i = 0; i < m_panes.size(); ++i) {
            const auto& pane = m_panes[i].pane;
            if (!pane.shown && !pane.failed) return nameOf(pane.path) + " is read again and again";
            bool other = false;
            for (std::size_t j = 0; j < m_panes.size(); ++j) other = other || (j != i && sameName(m_panes[j].pane.path, pane.path));
            if (listed && !pane.shown && !other && m_files.contains(nameOf(pane.path))) return nameOf(pane.path) + " is there, and its pane is empty";
        }
        return {};
    }
    int followed{}, readOther{};   // so that the test knows that the stories have something in them
private:
    struct Compared {
        Pane pane;
        bool opened{};
        std::optional<Made> read{};     // by the worker, which has not delivered it yet
        Made picture{};
    };
    int below(int end) { return int(m_dice() % std::uint32_t(end)); }
    QString someName() { return QString(QChar('a' + below(6))); }
    void say(const QString& step) { if (m_steps) *m_steps << step; }
    static Pane asked(const QString& name) {
        Pane pane;
        pane.path = pane.readAs = pathOf(name);
        return pane;
    }
    bool proves() const { return m_system == "ntfs" || m_system == "linux"; }

    Made create() {
        Made file;
        file.id = ++m_last;
        file.number = m_last;
        if ((m_system == "linux" || m_system == "nobirth" || m_system == "fat") && !m_free.empty()) {
            file.number = *m_free.begin();     // numbers are used again there
            m_free.erase(m_free.begin());
        }
        file.born = file.id;
        file.linked = m_system == "linked";
        if (!proves()) file.size = 100 + file.id;
        return file;
    }
    void put(Made file, const QString& name) {
        m_changed = true;
        if (bornTravels(m_system) && m_born.contains(name) && below(4) > 0) file.born = m_born[name];
        m_born.remove(name);
        file.name = name;
        m_files[name] = file;
    }
    Made take(const QString& name) {
        const auto file = m_files.take(name);
        m_born[name] = file.born;
        m_left.insert({file.id, name});
        m_leftSince.insert({file.id, name});
        m_changed = true;
        return file;
    }
    void drop(const QString& name) { m_free.insert(take(name).number); }
    bool canTake(const QString& from, const QString& to) const { return m_left.count({m_files[from].id, to}) == 0; }

    void change() {
        const auto one = someName(), other = someName();
        const bool there = m_files.contains(one), both = there && one != other && m_files.contains(other);
        switch (below(6)) {
        case 0: case 1:
            if (!there || one == other || !canTake(one, other)) return;
            say("moved: " + one + " to " + other);
            {
                const auto file = take(one);
                if (both) drop(other);
                put(file, other);
            }
            return;
        case 2:
            if (!both || !canTake(one, other) || !canTake(other, one)) return;
            say("change places: " + one + ' ' + other);
            {
                const auto first = take(one), second = take(other);
                put(second, one);
                put(first, other);
            }
            return;
        case 3:
            if (!there) return;
            say("saved: " + one);
            ++m_files[one].version;
            m_changed = true;
            return;
        case 4:
            say("new: " + one);
            if (there) drop(one);
            put(create(), one);
            return;
        case 5:
            if (!there || m_files.size() < 3) return;
            say("deleted: " + one);
            drop(one);
            return;
        }
    }
    void renameInTheApp() {
        const auto from = nameOf(m_panes[below(int(m_panes.size()))].pane.path), to = someName();
        if (!m_files.contains(from) || m_files.contains(to) || !canTake(from, to)) return;
        say("renamed by the app: " + from + " to " + to);
        put(take(from), to);
        for (auto& one : m_panes) {
            auto& pane = one.pane;
            if (!sameName(pane.path, pathOf(from)) || pane.lost) continue;
            if (pane.shown) {
                if (pane.contents.endsWith(pane.path)) pane.contents = pane.contents.chopped(pane.path.size()) + pathOf(to);
                pane.path = pathOf(to);
                pane.older = 0;
            } else {
                pane = asked(to);
                one.opened = false;
            }
        }
    }
    void work(Compared& one) {
        auto& pane = one.pane;
        if (pane.shown || pane.failed) return;
        const auto name = nameOf(pane.path);
        if (!one.opened) {
            one.opened = true;
            one.read.reset();
            if (m_files.contains(name)) one.read = m_files[name];
            if (one.read && m_system == "changing") one.read->number = ++m_last;
            say("opened: " + (one.read ? text(*one.read) : QString(name + ", which isn't there")));
            if (one.read) return;              // otherwise it says so at once
        }
        say("delivered: " + name);
        one.opened = false;
        if (one.read) {
            one.picture = *one.read;
            if (pane.file.known && one.read->id != m_expected.value(name)) ++readOther;
        }
        deliver(pane, one.read ? contentsOf(*one.read, pane.path, m_system) : QString{});
    }
    void look(bool whole) {
        fs_watch::Snapshot all;
        all.directory = "/f";
        all.complete = whole;
        all.numbersLast = numbersLast(m_system);
        const bool failed = !whole && below(3) == 0;
        QStringList seen;
        for (auto& file : m_files) {
            if (failed || (!whole && below(2) == 0)) continue;
            if (m_system == "changing") file.number = ++m_last;
            all.entries.insert(fs_watch::key(pathOf(file.name)), {pathOf(file.name), revisionOf(file, m_system)});
            if (m_steps) seen << text(file);
            m_expected[file.name] = file.id;
        }
        m_changed = false;
        m_leftSince.clear();
        say("listed: " + seen.join(' ') + (whole ? "" : " ..."));
        m_coming = all;
    }
    QString hear() {
        const auto now = *std::exchange(m_coming, {});
        if (now.complete) m_left = m_leftSince;
        std::vector<Pane> panes;
        for (const auto& one : m_panes) panes.push_back(one.pane);
        const auto found = follow(panes, m_seen ? &*m_seen : nullptr, now, bornTravels(m_system));
        m_seen = now;
        QStringList said;
        for (std::size_t i = 0; i < m_panes.size(); ++i) {
            auto& one = m_panes[i];
            if (found[i].what == Answer::Read) one.opened = false;
            followed += found[i].what == Answer::Follow;
            if (m_steps) said << QString(nameOf(one.pane.path) + '>' + nameOf(found[i].path)) + (found[i].what == Answer::Read ? "*" : found[i].what == Answer::Lose ? "!" : "");
            carryOut(one.pane, found[i]);
        }
        say("heard: " + said.join(' '));
        if (m_changed) return {};              // it can't be compared with the folder any more
        for (const auto& one : m_panes) {
            if (!one.pane.shown) continue;
            const auto name = nameOf(one.pane.path);
            if (!now.entries.contains(fs_watch::key(one.pane.path))) {
                if (now.complete) return name + " is shown, and no file has that name";
                continue;
            }
            const auto& file = m_files[name];
            if (file.id != one.picture.id || file.version != one.picture.version) return name + " has the picture of another file, or an old one: " + text(one.picture);
        }
        return {};
    }

    const QString m_system;
    std::mt19937 m_dice;
    QStringList* m_steps;
    QMap<QString, Made> m_files;
    QMap<QString, int> m_born;          // of the file that had the name last
    QMap<QString, int> m_expected;      // which file each name had when it was listed last
    std::set<int> m_free;               // numbers of files that are gone
    std::set<std::pair<int, QString>> m_left, m_leftSince;   // names that files gave up since the last whole listing that arrived, and since the last one was made
    bool m_changed{};                   // the folder, since then
    int m_last{};
    std::optional<fs_watch::Snapshot> m_coming, m_seen;
    std::vector<Compared> m_panes;
};
}

class CompareFollowTests : public QObject {
    Q_OBJECT
private slots:
    void panesAndFiles_data() {
        QTest::addColumn<QString>("system");         // as in revisionOf
        QTest::addColumn<QString>("panes");          // the file that each was read from; ? is on its way, ! couldn't be shown, c<b:2: the app has renamed b to c
        QTest::addColumn<QStringList>("listings");   // the first one is what was known before
        QTest::addColumn<QStringList>("answers");    // to each of the others: b keeps its photo, b>c follows it, b* reads, b! is gone. b*b:1: the worker finds that file there. b=: its picture is newer than the listing
        QTest::addColumn<bool>("odd");               // the worker's answers never fit, or the app told a wrong name
        const auto row = [](const char* name, const char* system, const char* panes, const QStringList& listings, const QStringList& answers, bool odd = false) {
            QTest::addRow("%s: %s", system, name) << QString(system) << QString(panes) << listings << answers << odd;
        };
        for (const char* system : {"ntfs", "linux"}) {
            row("nothing changes", system, "a:1 b:2", {"a:1 b:2", "a:1 b:2", "a:1 b:2"}, {"a b", "a b"});
            row("another photo in its place", system, "a:1 b:2", {"a:1 b:2", "a:1 b:5", "a:1 b:5"}, {"a b*", "a b"});
            row("another photo with its creation time", system, "a:1 b:2", {"a:1 b:2", "a:1 b:5~2"}, {"a b*"});
            row("saved again", system, "a:1 b:2", {"a:1 b:2", "a:1 b:2'"}, {"a b*"});
            row("renamed and saved", system, "a:1 b:2", {"a:1 b:2", "a:1 c:2'"}, {"a b>c*"});
            row("gone and back", system, "a:1 b:2", {"a:1 b:2", "a:1", "a:1", "a:1 b:2"}, {"a b!", "a b!", "a b*"});
            row("gone and back under another name", system, "a:1 b:2", {"a:1 b:2", "a:1", "a:1 d:2"}, {"a b!", "a b>d*"});
            row("gone, and another one has its name", system, "a:1 b:2", {"a:1 b:2", "a:1", "a:1 b:5"}, {"a b!", "a b*"});
            row("a second name for the same file", system, "a:1 b:2&", {"a:1 b:2&", "a:1 c:2&"}, {"a b!"});
            row("renamed before it was read", system, "a:1 b:2?", {"a:1 b:2", "a:1 c:2"}, {"a b>c*"});
            row("replaced before it was read", system, "a:1 b:2?", {"a:1 b:2", "a:1 b:5"}, {"a b*"});
            row("gone, and two new ones after it", system, "a:1 b:2", {"a:1 b:2", "a:1", "a:1 b:5", "a:1 b:6", "a:1 b:6"}, {"a b!", "a b*", "a b*", "a b"});
            row("only the case of its name changes", system, "a:1 b:2", {"a:1 b:2", "a:1 B:2", "a:1 B:2"}, {"a b>B", "a B"});
            row("nothing changes before it was read", system, "a:1 b:2?", {"a:1 b:2", "a:1 b:2"}, {"a b"});
            row("half written", system, "a:1 b:2!", {"a:1 b:2", "a:1 b:2", "a:1 b:2'"}, {"a b", "a b*"});
            // A folder with very many files, or one that changes while it is listed.
            row("cut off", system, "a:1 b:2", {"a:1 b:2", "a:1 ...", "a:1 b:2"}, {"a b", "a b"});
            row("replaced behind a cut", system, "a:1 b:2", {"a:1 b:2", "a:1 ...", "a:1 b:5"}, {"a b", "a b*"});
            row("renamed behind a cut", system, "a:1 b:2", {"a:1 b:2", "a:1 ...", "a:1 c:2"}, {"a b", "a b>c"});
            row("cut off, with its new name", system, "a:1 b:2", {"a:1 b:2", "a:1 c:2 ..."}, {"a b>c"});
            row("cut off, with another photo in its place", system, "a:1 b:2", {"a:1 b:2", "a:1 b:5 ..."}, {"a b*"});
            row("a listing that fails", system, "a:1 b:2", {"a:1 b:2", "...", "a:1 b:2"}, {"a b", "a b"});
            row("replaced behind a listing that fails", system, "a:1 b:2", {"a:1 b:2", "...", "a:1 b:5"}, {"a b", "a b*"});
            row("couldn't be shown, and is there after a cut", system, "a:1 b:2!", {"a:1 b:2", "a:1 ...", "a:1 b:2"}, {"a b", "a b*"});
            // The comparison begins before the folder has been listed.
            row("the first listing", system, "a:1 b:2", {"none", "a:1 b:2", "a:1 c:2"}, {"a b", "a b>c"});
            row("replaced before the first listing", system, "a:1 b:2", {"none", "a:1 b:5", "a:1 b:5"}, {"a b*", "a b"});
            row("gone before the first listing", system, "a:1 b:2", {"none", "a:1", "a:1", "a:1 b:2"}, {"a b*", "a b", "a b*"});
            row("a listing that is cut before its name", system, "a:1 b:2", {"none", "a:1 ...", "a:1 b:2"}, {"a b", "a b"});
            row("another one takes the name of one that no listing has", system, "a:1 b:9", {"a:1 b:2", "b:1", "b:1"}, {"a>b b!", "b b!"});
            row("gone after a listing that was cut", system, "a:1 b:2", {"none", "a:1 ...", "a:1", "a:1"}, {"a b", "a b*", "a b"});
            row("the answers never fit, and it goes behind a cut", system, "a:1 b:9", {"none", "a:1 b:5", "a:1 ...", "a:1", "a:1"}, {"a b*", "a b", "a b!", "a b!"}, true);
            row("the answers never fit", system, "a:1 b:9", {"none", "a:1 b:5", "a:1 b:5", "a:1 b:5", "a:1 b:5'", "a:1 b:5'"}, {"a b*", "a b", "a b", "a b*", "a b"}, true);
            // The app renames one, and listings from before that arrive.
            row("the app was faster", system, "a:1 c<b:2", {"a:1 b:2", "a:1 b:2", "a:1 b:2", "a:1 c:2", "a:1 b:2"}, {"a c", "a c", "a c", "a c>b"});
            row("another one has the old name already", system, "a:1 c<b:2", {"a:1 b:2", "b:1 c:2", "b:1 c:2"}, {"a>b c", "b c"});
            row("the app's new name isn't there", system, "a:1 c<b:2", {"a:1 b:2", "a:1 b:2", "a:1 b:2", "a:1 b:2"}, {"a c", "a c", "a c>b"});
            row("the app told of it too late", system, "d<c:2", {"c:2 d:3", "c:2 d:3", "c:2 d:3", "c:2 d:3"}, {"d", "d", "d>c"}, true);
        }
        row("numbers move up", "linux", "a:1 b:2 c:3", {"a:1 b:2 c:3", "a:1 c:2 d:3"}, {"a b>c c>d"});
        row("numbers move up", "ntfs", "a:1 b:2 c:3", {"a:1 b:2 c:3", "a:1 c:2~3 d:3", "a:1 c:2~3 d:3"}, {"a b>c c>d", "a c d"});
        row("all numbers move up", "linux", "a:1 b:2", {"a:1 b:2 c:3", "b:1 c:2 d:3"}, {"a>b b>c"});
        row("all numbers move up", "ntfs", "a:1 b:2", {"a:1 b:2 c:3", "b:1~2 c:2~3 d:3"}, {"a>b b>c"});
        row("two change places and back", "linux", "a:1 b:2 c:3", {"a:1 b:2 c:3", "a:1 b:3 c:2", "a:1 b:2 c:3"}, {"a b>c c>b", "a c>b b>c"});
        row("two change places and back", "ntfs", "a:1 b:2 c:3", {"a:1 b:2 c:3", "a:1 b:3~2 c:2~3", "a:1 b:2 c:3"}, {"a b>c c>b", "a c>b b>c"});
        row("three change places", "linux", "a:1 b:2 c:3", {"a:1 b:2 c:3", "a:3 b:1 c:2", "a:3 b:1 c:2"}, {"a>b b>c c>a", "b c a"});
        row("three change places", "ntfs", "a:1 b:2 c:3", {"a:1 b:2 c:3", "a:3~1 b:1~2 c:2~3", "a:3~1 b:1~2 c:2~3"}, {"a>b b>c c>a", "b c a"});
        row("one takes the place of one that is gone", "linux", "a:1 b:2 c:3", {"a:1 b:2 c:3", "a:1 b:3", "a:1 b:3"}, {"a b! c>b", "a b! b"});
        row("one takes the place of one that is gone", "ntfs", "a:1 b:2 c:3", {"a:1 b:2 c:3", "a:1 b:3~2", "a:1 b:3~2"}, {"a b! c>b", "a b! b"});
        row("its number has been given to a new file", "linux", "a:1 b:2", {"a:1 b:2", "a:1 c:2~9"}, {"a b!"});
        row("its number has been given to a new file with its name", "linux", "a:1 b:2", {"a:1 b:2", "a:1 b:2~9"}, {"a b*"});
        // Neither its creation time nor its contents are left to know it by.
        row("moved up and saved", "ntfs", "a:1 b:2", {"a:1 b:2 c:3", "a:1 c:2~3'"}, {"a b!"});
        // The worker can't prove what it read, so two listings have to agree first.
        row("renamed", "fat", "a:1 b:2", {"a:1 b:2", "a:1 b:2", "a:1 c:2", "a:1 c:2"}, {"a b", "a b>c*", "a c"});
        row("renamed at once", "fat", "a:1 b:2", {"a:1 b:2", "a:1 c:2"}, {"a b!"});
        row("replaced", "fat", "a:1 b:2", {"a:1 b:2", "a:1 b:5"}, {"a b*"});
        // Its number may have been given to another file there, so with other contents it proves nothing.
        row("renamed and saved", "fat", "a:1 b:2", {"a:1 b:2", "a:1 b:2", "a:1 c:2'"}, {"a b", "a b!"});
        row("renamed and saved", "changing", "a:1 b:2", {"a:1 b:2", "a:5~1 c:2'"}, {"a b!"});
        row("two change places in the folder", "fat", "b:2 c:3", {"b:2 c:3", "b:2 c:3", "b:2~3 c:3~2"}, {"b c", "b* c*"});
        row("replaced behind a cut", "fat", "a:1 b:2", {"a:1 b:2", "a:1 b:2", "a:1 ...", "a:1 b:5"}, {"a b", "a b", "a b*"});
        // Nobody can say which file is which.
        row("nothing changes", "share", "a:1 b:2", {"a:1 b:2", "a:1 b:2"}, {"a b"});
        row("renamed", "share", "a:1 b:2", {"a:1 b:2", "a:1 b:2", "a:1 c:2"}, {"a b", "a b!"});
        row("saved again", "share", "a:1 b:2", {"a:1 b:2", "a:1 b:2", "a:1 b:2'"}, {"a b", "a b*"});
        row("two change places", "share", "b:2 c:3", {"b:2 c:3", "b:2 c:3", "b:3 c:2"}, {"b c", "b* c*"});
        row("nothing changes", "nobirth", "a:1 b:2", {"a:1 b:2", "a:1 b:2", "a:1 b:2"}, {"a b", "a b"});
        row("renamed", "nobirth", "a:1 b:2", {"a:1 b:2", "a:1 b:2", "a:1 c:2"}, {"a b", "a b!"});
        row("saved again", "nobirth", "a:1 b:2", {"a:1 b:2", "a:1 b:2", "a:1 b:2'"}, {"a b", "a b*"});
        for (const char* system : {"fat", "share", "nobirth"}) {
            row("replaced behind a cut, and known to nobody", system, "a:1 b:2", {"a:1 b:2", "a:1 ...", "a:1 b:5", "a:1 b:5"}, {"a b", "a b*", "a b"});
            row("a listing that fails", system, "a:1 b:2", {"a:1 b:2", "...", "a:1 b:2", "a:1 b:2"}, {"a b", "a* b*", "a b"});
            row("the first listing", system, "a:1 b:2", {"none", "a:1 b:2", "a:1 b:2"}, {"a* b*", "a b"});
            row("the first listing before it was read", system, "a:1? b:2?", {"none", "a:1 b:2", "a:1 b:2"}, {"a* b*", "a b"});
            row("gone before the first listing", system, "a:1 b:2", {"none", "a:1", "a:1"}, {"a* b*", "a b"});
        }
        // The program saves b and then calls it d, and a is called b. The worker comes after that, the listing before it.
        for (const char* system : {"share", "nobirth"}) row("the worker finds another photo", system, "b:2", {"a:1 b:2", "a:1 b:2'", "b:1 d:2'", "b:1 d:2'"}, {"b*b:1", "b*", "b"});
        row("the worker finds another photo", "fat", "b:2", {"a:1 b:2", "a:1 b:2'", "b:1 d:2'", "b:1 d:2'"}, {"b*b:1", "b>d*", "d"});
        row("the worker finds another photo", "ntfs", "b:2&", {"a:1& b:2&", "a:1& b:2'&", "b:1& d:2'&", "b:1& d:2'&"}, {"b*b:1&", "b*", "b"});
        row("the worker finds another photo", "ntfs", "b:2", {"a:1 b:2", "a:1 b:2'", "b:1~2 d:2'", "b:1~2 d:2'"}, {"b*b:1~2", "b", "b"});
        row("the worker finds the photo of another pane", "fat", "a:1 b:2", {"a:1 b:2", "a:1 b:2'", "b:1 d:2'", "b:1 d:2'"}, {"a b*b:1", "a>b* b>d*", "b d"});
        // The same change, but the picture came while a listing was made that had looked at b before.
        row("the picture is newer than the listing", "fat", "b:1", {"a:1 b:2", "a:1 b:2", "b:1 d:2", "b:1 d:2"}, {"b=", "b>d*", "d"});
        row("the picture is newer than the listing", "ntfs", "b:1~2", {"a:1 b:2", "a:1 b:2", "b:1~2 d:2", "b:1~2 d:2"}, {"b*b:1~2", "b", "b"});
        row("replaced behind a cut, with a second name", "ntfs", "a:1 b:2&", {"a:1 b:2&", "a:1 ...", "a:1 b:5", "a:1 b:5"}, {"a b", "a b*", "a b"});
        // Its name, size and times say that it is the same file.
        row("other numbers each time", "changing", "a:1 b:2", {"a:1 b:2", "a:5~1 b:6~2", "a:7~1 b:8~2"}, {"a b", "a b"});
        row("other numbers for the worker too", "changing", "a:3~1 b:4~2", {"a:1 b:2", "a:5~1 b:6~2", "a:7~1 b:8~2", "a:3~1 b:4~2"}, {"a*a:8~1 b*b:9~2", "a b", "a b"});
        row("other numbers, and another photo in its place", "changing", "a:1 b:2", {"a:1 b:2", "a:5~1 b:6~3", "a:7~1 b:8~3"}, {"a b*", "a b"});
        row("other numbers, and two change places", "changing", "a:1 b:2", {"a:1 b:2", "a:5~2 b:6~1", "a:7~2 b:8~1"}, {"a* b*", "a b"});
        row("one other number", "fat", "a:1 b:2", {"a:1 b:2", "a:1 b:2", "a:1 b:5~2"}, {"a b", "a b*"});
        row("all numbers are other ones", "fat", "a:1 b:2", {"a:1 b:2", "a:1 b:2", "a:5~1 b:6~2"}, {"a b", "a* b*"});
        // Only their numbers tell these apart.
        row("two that are alike change places", "vfat", "a:1 b:2", {"a:1 b:2", "a:2 b:1", "a:2 b:1"}, {"a>b b>a", "b a"});
        row("the numbers of two that are alike move up", "vfat", "a:1 b:2", {"a:1 b:2", "b:1 c:2", "b:1 c:2"}, {"a>b b>c", "b c"});
        row("one takes the place of another that is alike", "vfat", "a:1 b:2", {"a:1 b:2", "b:1", "b:1"}, {"a>b b!", "b b!"});
    }
    void panesAndFiles() {
        QFETCH(QString, system);
        QFETCH(QStringList, listings);
        QFETCH(QStringList, answers);
        QFETCH(bool, odd);
        QFETCH(QString, panes);
        std::vector<Pane> all;
        std::vector<Made> pictures;                  // what each pane shows
        for (auto text : panes.split(' ')) {
            Pane pane;
            pane.failed = text.endsWith('!');
            pane.shown = !pane.failed && !text.endsWith('?');
            if (!pane.shown) text.chop(1);
            const auto file = made(text.section('<', -1));
            pane.readAs = pathOf(file.name);
            pane.path = text.contains('<') ? pathOf(text.section('<', 0, 0)) : pane.readAs;
            if (pane.shown) pane.contents = contentsOf(file, pane.path, system);
            all.push_back(pane);
            pictures.push_back(file);
        }
        QCOMPARE(answers.size(), listings.size() - 1);
        for (int step = 1; step < listings.size(); ++step) {
            const auto before = listing(listings[step - 1], system), after = listing(listings[step], system);
            const auto found = follow(all, before ? &*before : nullptr, *after, bornTravels(system));
            QCOMPARE(found.size(), all.size());
            auto expected = answers[step - 1].split(' ');
            QCOMPARE(std::size_t(expected.size()), all.size());
            std::vector<std::optional<Made>> others(all.size());   // what the worker finds, if not the file of the listing
            std::vector<bool> newer(all.size());
            for (std::size_t i = 0; i < all.size(); ++i) {
                auto& answer = expected[qsizetype(i)];
                newer[i] = answer.endsWith('=');
                if (newer[i]) answer.chop(1);
                const auto star = answer.indexOf('*');
                if (star < 0 || star + 1 == answer.size()) continue;
                others[i] = made(answer.mid(star + 1));
                answer.truncate(star + 1);
            }
            QStringList said;
            for (std::size_t i = 0; i < all.size(); ++i) {
                const auto &was = nameOf(all[i].path), &now = nameOf(found[i].path);
                said << QString(was == now ? was : was + '>' + now) + (found[i].what == Answer::Read ? "*" : found[i].what == Answer::Lose ? "!" : "");
                QCOMPARE(found[i].what == Answer::Follow, !sameName(was, now) && found[i].what != Answer::Read);
            }
            QCOMPARE(said.join(' '), expected.join(' '));
            for (std::size_t i = 0; i < all.size(); ++i) {   // with a worker that is done at once
                auto& pane = all[i];
                const auto& answer = found[i];
                carryOut(pane, answer);
                const auto listed = fileIn(listings[step], nameOf(pane.path));
                if (answer.what == Answer::Lose) QVERIFY(pane.lost);
                if (answer.what == Answer::Read) {
                    const auto file = others[i] ? others[i] : listed;
                    deliver(pane, !file ? QString{} : odd ? "r1:" + QString(64, 'f') + ':' + pane.path : contentsOf(*file, pane.path, system));
                    if (file) pictures[i] = *file;
                }
                if (!pane.shown) continue;
                QVERIFY(pane.contents.endsWith(':' + pane.path));
                // Name and picture belong to the same file, and the proof is the one that a worker would give now.
                if (!listed || odd || others[i] || newer[i]) continue;
                if (system == "changing") QCOMPARE(pictures[i].born, listed->born);
                else QCOMPARE(pictures[i].number, listed->number);
                QCOMPARE(pictures[i].version, listed->version);
                if (isProven(pane.contents) && !pane.readAgain) QVERIFY(wasReadFrom(pane.contents, revisionOf(*listed, system)));
            }
        }
    }
    void anyStory_data() {
        QTest::addColumn<QString>("system");
        for (const char* system : {"ntfs", "linked", "linux", "nobirth", "fat", "share", "changing"}) QTest::newRow(system) << QString(system);
    }
    void anyStory() {
        QFETCH(QString, system);
        int followed = 0, readOther = 0;
        for (quint32 seed = 1; seed <= 200; ++seed) {
            Story story(system, seed, nullptr);
            if (const auto wrong = story.tell(40); !wrong.isEmpty()) {
                QStringList steps;
                Story(system, seed, &steps).tell(40);
                QFAIL(qPrintable(QString("%1, seed %2: %3\n  %4").arg(system).arg(seed).arg(wrong, steps.join("\n  "))));
            }
            followed += story.followed;
            readOther += story.readOther;
        }
        QVERIFY(readOther > 0);
        if (system == "ntfs" || system == "linux") QVERIFY(followed > 0);
    }
    // The watcher reports every few seconds, also when nothing has changed, so the same pane is asked about again and again.
    void photosOfOtherFoldersAreLeftAlone_data() {
        QTest::addColumn<bool>("shown");
        QTest::addColumn<bool>("proven");
        QTest::addColumn<bool>("readAgain");
        QTest::addColumn<bool>("lost");
        QTest::newRow("shown") << true << true << false << false;
        QTest::newRow("shown, without a proof") << true << false << false << false;
        QTest::newRow("shown, read twice") << true << true << true << false;
        QTest::newRow("on its way") << false << false << false << false;
        QTest::newRow("gone") << false << false << false << true;
    }
    void photosOfOtherFoldersAreLeftAlone() {
        QFETCH(bool, shown); QFETCH(bool, proven); QFETCH(bool, readAgain); QFETCH(bool, lost);
        Pane pane;
        pane.path = pane.readAs = "/g/b";
        if (shown) pane.contents = proven ? contentsOf(made("b:2"), pane.path, "linux") : "stamp:1:" + pane.path;
        pane.shown = shown;
        pane.failed = pane.lost = lost;
        pane.readAgain = readAgain;
        const auto contents = pane.contents;
        const auto before = listing("a:1 b:2", "linux");
        for (const char* now : {"a:1", "a:1", "a:1 b:3", "a:1 b:3"}) {   // there a photo of that name goes, and another one comes
            const auto after = listing(now, "linux");
            const auto found = follow({pane}, &*before, *after).front();
            QCOMPARE(found.what, Answer::Keep);
            QCOMPARE(found.path, QString("/g/b"));
            QCOMPARE(found.contents, contents);
            QCOMPARE(found.lost, lost);
            QCOMPARE(found.readAgain, readAgain);
            static_cast<PaneFile&>(pane) = found;
        }
    }
};
QTEST_APPLESS_MAIN(CompareFollowTests)
#include "compare_follow_tests.moc"
