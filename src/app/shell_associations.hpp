#pragma once
// B8A: the entry of this program among the apps that the file manager offers for photos. Only for this user, only when the person
// asks for it, and nothing of it outlives remove(). It never changes which app is the default. The installer (F6) calls the same
// functions. All of them read and write, so never on the interface's thread.
#include <QString>
#include <QStringList>

namespace glancelot::shell_associations {
struct Place {
    QString base;  // Windows: a key below HKEY_CURRENT_USER, "Software" for the real one. Elsewhere: the user's data folder.
    bool tell{};   // the system reads its list again afterwards
};
Place ownPlace();
QString ownProgram(); // what the file manager starts; on Linux the packaged script, where there is one

// Off: there is no entry. Outdated: it names a program that has gone, or other types. OtherCopy: it starts another copy that is there.
enum class State { Off, On, Outdated, OtherCopy };

QStringList types(); // ".jpg", ...: what this build reads. The one place that D2's capability model takes over.
State state(const Place& place, const QString& program);
bool add(const Place& place, const QString& program); // also brings an entry up to date; when it fails, nothing is left
bool remove(const Place& place);                      // also an entry of another version or copy; others' entries stay
}
