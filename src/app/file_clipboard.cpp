#include "file_clipboard.hpp"
#include "fs_revision.hpp"
#include "name_guard.hpp"
#include <QClipboard>
#include <QGuiApplication>
#include <QUrl>
#include <QUuid>
#include <algorithm>

namespace glancelot {
namespace {
const QString kMark = QStringLiteral("application/x-glancelot-files");
struct Written { QByteArray mark; QPointer<QMimeData> data; }; // the system has one clipboard, so there is one of these
Written& written() { static Written last; return last; }
QByteArray newMark() { return QUuid::createUuid().toByteArray(QUuid::WithoutBraces); }
const QByteArray& thisProgram() { static const QByteArray start = newMark(); return start; } // every mark from here begins with it
bool isThere() {
    const auto& last = written();
    if (last.mark.isEmpty() || !last.data) return false; // Qt deletes it when another program takes over; then nobody has to be asked
    const auto* there = QGuiApplication::clipboard()->mimeData();
    return there && there->data(kMark) == last.mark;
}
bool write(QMimeData* data) {
    written() = {thisProgram() + newMark(), data}; // before the clipboard says that it has changed
    data->setData(kMark, written().mark);
    if (FileClipboard::refusesForTesting) delete data; else QGuiApplication::clipboard()->setMimeData(data);
    if (isThere()) return true;
    written() = {};
    return false;
}
}

FileClipboard::FileClipboard(QObject* parent) : QObject(parent) {
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, [this] {
        if (mark_.isEmpty() || ours()) return;
        mark_.clear();
        setCut({});
        emit lost();
    });
}
bool FileClipboard::copyFiles(const QStringList& paths) {
    QList<QUrl> urls;
    QStringList lines;
    for (const auto& path : paths) { urls << QUrl::fromLocalFile(path); lines << QDir::toNativeSeparators(path); }
    auto* data = new QMimeData;
    data->setUrls(urls);
#ifdef Q_OS_WIN
    data->setText(lines.join(QStringLiteral("\r\n")));
#else
    data->setText(lines.join(QLatin1Char('\n')));
#endif
    return write(data);
}
bool FileClipboard::put(const QStringList& paths, bool cut) {
    if (paths.isEmpty()) return false;
    const bool alone = cut || std::ranges::any_of(paths, [](const QString& path) { return name_guard::ambiguous({path}); });
    mark_.clear(); // one list takes the place of the other, and none is lost
    if (alone ? write(new QMimeData) : copyFiles(paths)) mark_ = written().mark;
    setCut(cut && !mark_.isEmpty() ? paths : QStringList());
    return !mark_.isEmpty();
}
void FileClipboard::adopt() {
    mark_ = isThere() ? written().mark : QByteArray();
    setCut({});
}
bool FileClipboard::ours() const { return !mark_.isEmpty() && mark_ == written().mark && isThere(); }
bool FileClipboard::vacant() const { const auto* there = QGuiApplication::clipboard()->mimeData(); return !there || there->formats().isEmpty(); }
bool FileClipboard::othersFiles() const {
    const auto* there = QGuiApplication::clipboard()->mimeData();
    return there && there->hasUrls() && !there->data(kMark).startsWith(thisProgram()); // after a copy that failed, an older one can still be there
}
bool FileClipboard::otherWindows() const {
    const auto* there = QGuiApplication::clipboard()->mimeData();
    return there && there->hasFormat(kMark) && !there->data(kMark).startsWith(thisProgram());
}
bool FileClipboard::isCut(const QString& path) const { return !cut_.isEmpty() && cut_.contains(fs_watch::key(path)); }
void FileClipboard::forget() {
    const bool there = ours();
    mark_.clear();
    setCut({});
    if (there) QGuiApplication::clipboard()->clear();
}
void FileClipboard::setCut(const QStringList& paths) {
    if (cut_.isEmpty() && paths.isEmpty()) return;
    cut_.clear();
    for (const auto& path : paths) cut_.insert(fs_watch::key(path));
    emit cutsChanged();
}
}
