// C3: the rules for compared photos when the folder has changed (src/app/compare_follow.hpp), with made-up listings. So the rules for
// Windows are tested on Linux too, and no file is touched. tests/compare_panes_tests.cpp has a few of them with real files.
#include <QtTest>
#include <QRegularExpression>
#include <optional>
#include "compare_follow.hpp"

using namespace glancelot::compare_follow;

namespace {
// A file as a row writes it: its name, its number, and after ~ whose creation time it has if not its own. Each ' is a change of its
// contents, & a second name somewhere else. "c:2~3" is called c, and is the file with the number 2.
struct Made { QString name; int number{}, born{}, version{}; bool linked{}; };
Made made(const QString& text) {
    static const QRegularExpression form("^(\\w):(\\d)(?:~(\\d))?('*)(&?)$");
    const auto part = form.match(text);
    if (!part.hasMatch()) qFatal("%s", qPrintable("not a file: " + text));
    const int number = part.captured(2).toInt();
    return {part.captured(1), number, part.captured(3).isEmpty() ? number : part.captured(3).toInt(), int(part.captured(4).size()), !part.captured(5).isEmpty()};
}
QString pathOf(const QString& name) { return "/f/" + name; }
QString nameOf(const QString& path) { return path.section('/', -1); }
// "fat" keeps no time of change, and a "share" doesn't number its files. All files have the same size.
fs_watch::Revision revisionOf(const Made& file, const QString& system) {
    fs_watch::Revision revision;
    revision.known = revision.regular = true;
    revision.volume = 1;
    revision.object = system == "share" ? 0 : file.number;
    revision.born = 10 + file.born;
    revision.size = 100;
    revision.modified = 1000 + file.version;
    revision.changed = system == "fat" ? 0 : 100000 + 1000 * file.name.at(0).unicode() + 10 * file.number + file.version;
    revision.links = file.linked ? 2 : 1;
    return revision;
}
// "..." at the end: the listing was cut off. "none": there is no listing yet.
std::optional<fs_watch::Snapshot> listing(const QString& text, const QString& system) {
    if (text == "none") return {};
    fs_watch::Snapshot all;
    all.directory = "/f";
    all.complete = !text.endsWith("...");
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
}

class CompareFollowTests : public QObject {
    Q_OBJECT
private slots:
    void panesAndFiles_data() {
        QTest::addColumn<QString>("system");         // ntfs, linux, fat, share
        QTest::addColumn<QString>("panes");          // the file that each was read from; ? is on its way, ! couldn't be shown, c<b:2: the app has renamed b to c
        QTest::addColumn<QStringList>("listings");   // the first one is what was known before
        QTest::addColumn<QStringList>("answers");    // to each of the others: b keeps its photo, b>c follows it, b* reads, b! is gone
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
            row("nothing changes before it was read", system, "a:1 b:2?", {"a:1 b:2", "a:1 b:2"}, {"a b"});
            row("half written", system, "a:1 b:2!", {"a:1 b:2", "a:1 b:2", "a:1 b:2'"}, {"a b", "a b*"});
            // A folder with very many files, or one that changes while it is listed.
            row("cut off", system, "a:1 b:2", {"a:1 b:2", "a:1 ...", "a:1 b:2"}, {"a b", "a b"});
            row("replaced behind a cut", system, "a:1 b:2", {"a:1 b:2", "a:1 ...", "a:1 b:5"}, {"a b", "a b*"});
            row("renamed behind a cut", system, "a:1 b:2", {"a:1 b:2", "a:1 ...", "a:1 c:2"}, {"a b", "a b>c"});
            row("cut off, with its new name", system, "a:1 b:2", {"a:1 b:2", "a:1 c:2 ..."}, {"a b>c"});
            row("cut off, with another photo in its place", system, "a:1 b:2", {"a:1 b:2", "a:1 b:5 ..."}, {"a b*"});
            row("couldn't be shown, and is there after a cut", system, "a:1 b:2!", {"a:1 b:2", "a:1 ...", "a:1 b:2"}, {"a b", "a b*"});
            // The comparison begins before the folder has been listed.
            row("the first listing", system, "a:1 b:2", {"none", "a:1 b:2", "a:1 c:2"}, {"a b", "a b>c"});
            row("replaced before the first listing", system, "a:1 b:2", {"none", "a:1 b:5", "a:1 b:5"}, {"a b*", "a b"});
            row("gone before the first listing", system, "a:1 b:2", {"none", "a:1", "a:1", "a:1 b:2"}, {"a b*", "a b", "a b*"});
            row("a listing that is cut before its name", system, "a:1 b:2", {"none", "a:1 ...", "a:1 b:2"}, {"a b", "a b"});
            row("the answers never fit", system, "a:1 b:9", {"none", "a:1 b:5", "a:1 b:5", "a:1 b:5", "a:1 b:5'", "a:1 b:5'"}, {"a b*", "a b", "a b", "a b*", "a b"}, true);
            // The app renames one, and listings from before that arrive.
            row("the app was faster", system, "a:1 c<b:2", {"a:1 b:2", "a:1 b:2", "a:1 b:2", "a:1 c:2", "a:1 b:2"}, {"a c", "a c", "a c", "a c>b"});
            row("the app's new name isn't there", system, "a:1 c<b:2", {"a:1 b:2", "a:1 b:2", "a:1 b:2", "a:1 b:2"}, {"a c", "a c", "a c>b"});
            row("the app told of it too late", system, "d<c:2", {"c:2 d:3", "c:2 d:3", "c:2 d:3", "c:2 d:3"}, {"d", "d", "d>c"}, true);
        }
        row("numbers move up", "linux", "a:1 b:2 c:3", {"a:1 b:2 c:3", "a:1 c:2 d:3"}, {"a b>c c>d"});
        row("numbers move up", "ntfs", "a:1 b:2 c:3", {"a:1 b:2 c:3", "a:1 c:2~3 d:3", "a:1 c:2~3 d:3"}, {"a b>c c>d", "a c d"});
        row("all numbers move up", "linux", "a:1 b:2", {"a:1 b:2 c:3", "b:1 c:2 d:3"}, {"a>b b>c"});
        row("all numbers move up", "ntfs", "a:1 b:2", {"a:1 b:2 c:3", "b:1~2 c:2~3 d:3"}, {"a>b b>c"});
        row("two change places and back", "linux", "a:1 b:2 c:3", {"a:1 b:2 c:3", "a:1 b:3 c:2", "a:1 b:2 c:3"}, {"a b>c c>b", "a c>b b>c"});
        row("two change places and back", "ntfs", "a:1 b:2 c:3", {"a:1 b:2 c:3", "a:1 b:3~2 c:2~3", "a:1 b:2 c:3"}, {"a b>c c>b", "a c>b b>c"});
        row("one takes the place of one that is gone", "linux", "a:1 b:2 c:3", {"a:1 b:2 c:3", "a:1 b:3", "a:1 b:3"}, {"a b! c>b", "a b! b"});
        row("one takes the place of one that is gone", "ntfs", "a:1 b:2 c:3", {"a:1 b:2 c:3", "a:1 b:3~2", "a:1 b:3~2"}, {"a b! c>b", "a b! b"});
        row("its number has been given to a new file", "linux", "a:1 b:2", {"a:1 b:2", "a:1 c:2~9"}, {"a b!"});
        row("its number has been given to a new file with its name", "linux", "a:1 b:2", {"a:1 b:2", "a:1 b:2~9"}, {"a b*"});
        // Neither its creation time nor its contents are left to know it by.
        row("moved up and saved", "ntfs", "a:1 b:2", {"a:1 b:2 c:3", "a:1 c:2~3'"}, {"a b!"});
        // The worker can't prove what it read, so two listings have to agree first.
        row("renamed", "fat", "a:1 b:2", {"a:1 b:2", "a:1 b:2", "a:1 c:2"}, {"a b", "a b>c"});
        row("renamed at once", "fat", "a:1 b:2", {"a:1 b:2", "a:1 c:2"}, {"a b!"});
        row("replaced", "fat", "a:1 b:2", {"a:1 b:2", "a:1 b:5"}, {"a b*"});
        row("two change places in the folder", "fat", "b:2 c:3", {"b:2 c:3", "b:2 c:3", "b:2~3 c:3~2"}, {"b c", "b* c*"});
        row("replaced behind a cut", "fat", "a:1 b:2", {"a:1 b:2", "a:1 b:2", "a:1 ...", "a:1 b:5"}, {"a b", "a b", "a b*"});
        // Nobody can say which file is which.
        row("nothing changes", "share", "a:1 b:2", {"a:1 b:2", "a:1 b:2"}, {"a b"});
        row("renamed", "share", "a:1 b:2", {"a:1 b:2", "a:1 b:2", "a:1 c:2"}, {"a b", "a b!"});
        row("saved again", "share", "a:1 b:2", {"a:1 b:2", "a:1 b:2", "a:1 b:2'"}, {"a b", "a b*"});
        row("two change places", "share", "b:2 c:3", {"b:2 c:3", "b:2 c:3", "b:3 c:2"}, {"b c", "b* c*"});
        row("other numbers each time", "linux", "a:1 b:2", {"a:1 b:2", "a:5~1 b:6~2", "a:7~1 b:8~2"}, {"a* b*", "a* b*"});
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
            const auto found = follow(all, before ? &*before : nullptr, *after, system != "linux");
            QCOMPARE(found.size(), all.size());
            QStringList said;
            for (std::size_t i = 0; i < all.size(); ++i) {
                const auto &was = nameOf(all[i].path), &now = nameOf(found[i].path);
                said << QString(was == now ? was : was + '>' + now) + (found[i].what == Answer::Read ? "*" : found[i].what == Answer::Lose ? "!" : "");
                QCOMPARE(found[i].what == Answer::Follow, was != now && found[i].what != Answer::Read);
            }
            QCOMPARE(said.join(' '), answers[step - 1]);
            for (std::size_t i = 0; i < all.size(); ++i) {   // as CompareController carries it out, with a worker that is done at once
                auto& pane = all[i];
                const auto& answer = found[i];
                static_cast<PaneFile&>(pane) = answer;
                pane.contents = answer.contents;
                const auto file = fileIn(listings[step], nameOf(pane.path));
                if (answer.what == Answer::Lose) {
                    QVERIFY(pane.lost);
                    pane.shown = false;
                    pane.failed = true;
                } else if (answer.what == Answer::Read) {
                    pane.shown = file.has_value();
                    pane.failed = !pane.shown;
                    pane.contents = !file ? QString{} : odd ? "r1:" + QString(64, 'f') + ':' + pane.path : contentsOf(*file, pane.path, system);
                    if (isProven(pane.contents) && !wasReadFrom(pane.contents, pane.file)) pane.file = {};
                    if (file) pictures[i] = *file;
                }
                if (!pane.shown) continue;
                QVERIFY(pane.contents.endsWith(':' + pane.path));
                // Name and picture belong to the same file, and the proof is the one that a worker would give now.
                if (!file || odd) continue;
                QCOMPARE(pictures[i].number, file->number);
                QCOMPARE(pictures[i].version, file->version);
                if (isProven(pane.contents)) QVERIFY(wasReadFrom(pane.contents, revisionOf(*file, system)));
            }
        }
    }
    void photosOfOtherFoldersAreLeftAlone() {
        Pane pane;
        pane.path = pane.readAs = "/g/b";
        pane.contents = contentsOf(made("b:2"), pane.path, "linux");
        pane.shown = true;
        const auto before = listing("a:1 b:2", "linux"), after = listing("a:1", "linux");
        const auto found = follow({pane}, &*before, *after);
        QCOMPARE(found.front().what, Answer::Keep);
        QCOMPARE(found.front().path, QString("/g/b"));
        QCOMPARE(found.front().contents, pane.contents);
    }
};
QTEST_APPLESS_MAIN(CompareFollowTests)
#include "compare_follow_tests.moc"
