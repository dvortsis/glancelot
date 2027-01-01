#include "glancelot/filmstrip_model.hpp"
#include "thumbnail_id.hpp"
#include <QDir>
#include <QFile>
#include <algorithm>
#include <utility>

namespace {
QString displayPath(const std::filesystem::path& path) {
#ifdef Q_OS_WIN
    return QString::fromStdWString(path.native());
#else
    return QFile::decodeName(path.native().c_str());
#endif
}
}

QString FilmstripModel::thumbnailSource(const QString& path, int edge, quint64 epoch) const {
    return "image://thumb/" + thumbnail_id::encode(epoch, edge, path);
}

FilmstripModel::FilmstripModel(QObject* parent) : QAbstractListModel(parent) {}
int FilmstripModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : int(files_.size()); }
int FilmstripModel::count() const { return int(files_.size()); }
int FilmstripModel::currentRow() const { return current_; }
quint64 FilmstripModel::epoch() const { return epoch_; }
QString FilmstripModel::pathAt(int row) const { return row >= 0 && row < count() ? displayPath(std::as_const(files_)[std::size_t(row)]) : QString{}; }

QVariant FilmstripModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= count()) return {};
    if (role == CurrentRole) return index.row() == current_;
    const QString path = pathAt(index.row());
    switch (role) {
    case NameRole: return path.mid(std::max(path.lastIndexOf(QLatin1Char('/')), path.lastIndexOf(QLatin1Char('\\'))) + 1);
    case PathRole: return path;
    default: return {};
    }
}

QHash<int, QByteArray> FilmstripModel::roleNames() const {
    return {{NameRole, "name"}, {PathRole, "path"}, {CurrentRole, "isCurrent"}};
}

void FilmstripModel::sync(const glancelot::NavigationSnapshot& snapshot) {
    const QString directory = displayPath(snapshot.directory);
    // Stepping hands over the same list, however large the folder is. Only another list is compared, up to the first difference.
    const bool same = directory == directory_ && (snapshot.files.same(files_) || snapshot.files == files_);
    int row = snapshot.row;
    if (row < 0 && !snapshot.current.empty()) {
        const auto at = std::find(snapshot.files.begin(), snapshot.files.end(), snapshot.current);
        if (at != snapshot.files.end()) row = int(at - snapshot.files.begin());
    }
    if (!same) {
        // A folder may have changed while it was not watched. Never reuse its old path-only
        // thumbnail cache entries when returning from another location. Ordinary stepping
        // and sort changes within the same folder keep their cache.
        if (directory != directory_) invalidate();
        const int oldCount = count();
        beginResetModel();
        directory_ = directory; files_ = snapshot.files; current_ = row;
        endResetModel();
        if (oldCount != count()) emit countChanged();
        emit currentRowChanged();
        return;
    }
    files_ = snapshot.files; // the same files, and from now on the same list
    if (row == current_) return;
    const int previous = current_;
    current_ = row;
    if (previous >= 0 && previous < count()) emit dataChanged(index(previous), index(previous), {CurrentRole});
    if (row >= 0) emit dataChanged(index(row), index(row), {CurrentRole});
    emit currentRowChanged();
}

void FilmstripModel::invalidate() {
    ++epoch_;
    emit epochChanged();
}
