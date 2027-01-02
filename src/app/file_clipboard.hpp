#pragma once
// CLIPBOARD-FIX: what was cut or copied here is always what the system's clipboard holds. Each write puts a mark of its own there, and a
// paste first looks whether that mark is still there. So the list is gone as soon as anything else is copied, here or in another program.
#include <QMimeData>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QStringList>

namespace glancelot {
class FileClipboard final : public QObject { // one per QML engine; "fileClipboard" in QML
    Q_OBJECT
    Q_PROPERTY(int cuts READ cuts NOTIFY cutsChanged) // how many items are cut
public:
    explicit FileClipboard(QObject* parent);
    int cuts() const { return int(cut_.size()); }
    // True: the clipboard has them. A copy is there for other programs too. What was cut is for Glancelot alone: another program would
    // move or copy the files without our checks. So is a copy with a name that Windows mixes up with another one.
    Q_INVOKABLE bool put(const QStringList& paths, bool cut);
    Q_INVOKABLE void adopt();             // what copyFiles() has just written takes the place of the list before it
    Q_INVOKABLE bool ours() const;        // the list is still what the clipboard holds
    Q_INVOKABLE bool othersFiles() const; // there are files, and another program put them there
    Q_INVOKABLE bool otherWindows() const; // another window of Glancelot has cut or copied something: each is a program of its own
    Q_INVOKABLE bool vacant() const;
    Q_INVOKABLE bool isCut(const QString& path) const;
    Q_INVOKABLE void forget();            // empties the clipboard, unless something else is there by now
    static inline bool refusesForTesting = false; // as while another program has the clipboard open
    static bool copyFiles(const QStringList& paths); // the files and their paths as text, as every program knows them. The list is lost by it
signals:
    void cutsChanged();
    void lost(); // something else is there now
private:
    void setCut(const QStringList& paths);
    QSet<QString> cut_;
    QByteArray mark_; // of the list
};
}
