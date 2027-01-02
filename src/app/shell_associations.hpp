#pragma once
// B8A: the entry of this program among the apps that the file manager offers for photos. Only for this user, only when the person
// asks for it, and nothing of it outlives remove(). It never changes which app is the default. The installer (F6) calls the same
// functions. All of them read and write, so never on the interface's thread.
#include <QString>
#include <QStringList>
#include <functional>

namespace glancelot::shell_associations {
struct Place {
    QString base; // Windows: a key below HKEY_CURRENT_USER, "Software" for the real one. Elsewhere: the user's data folder.
    std::function<void()> tell{}; // after a change, once: the system reads its list again
};
Place ownPlace();
QString ownProgram(); // what the file manager starts; on Linux the packaged script, where there is one

// Off: there is no entry. Outdated: it names a program that has gone, or other types. OtherCopy: it starts another copy that is there.
// Foreign: somebody has made a file of this name (Linux). It is theirs, so it stays as it is, and add() refuses.
enum class State { Off, On, Outdated, OtherCopy, Foreign };

QStringList types(); // ".jpg", ...: what this build reads. The one place that D2's capability model takes over.
State state(const Place& place, const QString& program);
bool add(const Place& place, const QString& program); // also brings an entry up to date; when it fails, nothing is left
bool remove(const Place& place);                      // also an entry of another version or copy; others' entries stay.
// For the installer. "add"; "update" for an entry that is there but names other types or a program that has gone; "remove", which leaves
// the entry of another copy that is still there. False for any other word, too.
bool apply(const QString& step, const Place& place, const QString& program);
// What the system itself has noted stays too: a choice that the person made on Windows, and a cache that lists other apps on Linux.
}
