#pragma once
// C3: what becomes of each compared photo when the watcher has listed the folder again. It reads nothing and changes nothing: two
// listings and the panes go in, an answer for each pane comes out. CompareController carries it out.
//
// A pane's name and its picture always belong to the same file. The pane follows that file to its new name, and where that isn't
// clear it reads again what its name means now, or says that the photo is gone.
#include "fs_source_token.hpp"
#include <vector>

namespace glancelot::compare_follow {
// Which file a pane has.
struct PaneFile {
    QString path{};                  // as it is called now
    QString readAs{};                // as it was called when its picture was read
    fs_watch::Revision file{};       // which file that is, once a listing has shown it
    int older{};                     // listings since the app renamed it that still had the old name
    bool lost{};                     // that file is gone
    bool readAgain{};                // nobody could say which file the picture is of, so this is the second try
};
struct Pane : PaneFile {
    QString contents{};              // what names them: the worker's proof of what it read, if it has one, and the path
    bool shown{}, failed{};          // neither: on its way
};
struct Answer : PaneFile {           // as it is afterwards
    enum What { Keep, Follow, Read, Lose } what{Keep};
    QString contents{};
};
// Whether the worker proved which file it read, and whether that was this one.
inline bool isProven(const QString& contents) { return contents.startsWith(QLatin1String("r1:")); }
inline bool wasReadFrom(const QString& contents, const fs_watch::Revision& file) {
    const auto token = fs_watch::sourceToken(file);
    return !token.isEmpty() && contents.startsWith(token + ':');
}
// Which file a pane has once a picture is there. Only a proof says that it is the one that was asked for, because the name can have
// gone to another one before the worker opened it. Otherwise the next listings say it. Later pictures of a request (not `first`) are
// of the same contents with more detail.
inline fs_watch::Revision fileRead(const QString& contents, const fs_watch::Revision& asked, bool first) {
    return (first || isProven(contents)) && !wasReadFrom(contents, asked) ? fs_watch::Revision{} : asked;
}
// Windows gives a file the creation time of another one whose name it takes within 15 seconds ("file system tunneling").
#ifdef Q_OS_WIN
inline constexpr bool kBornTravels = true;
#else
inline constexpr bool kBornTravels = false;
#endif
// An answer for each pane, in their order, all from the same two listings: with numbers moved up, the new name of one photo is the
// old name of the next. `before` is the listing that was answered last; null: there was none.
std::vector<Answer> follow(const std::vector<Pane>& panes, const fs_watch::Snapshot* before, const fs_watch::Snapshot& after, bool bornTravels = kBornTravels);
}
