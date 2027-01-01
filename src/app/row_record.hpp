#pragma once
// Private helper (not a public contract): which file a listing found under each of its names, by row number, for the commands that act
// on rows. It is small enough for every folder (about 80 bytes for a row), other than the names and identities that follow a renamed
// file. The listing's worker fills it while the rows are on screen already, and a command doesn't wait for that: the worker that it
// runs on looks at the rows it needs by itself. The first look at a row stays, whoever made it.
#include "fs_revision.hpp"
#include <QDir>
#include <QHash>
#include <QString>
#include <atomic>
#include <mutex>
#include <stop_token>
#include <utility>
#include <vector>

namespace directory_scan {
class RowRecord {
public:
    // Of rows whose listing isn't finished: only what has been asked for is kept.
    RowRecord() = default;
    // `index`: the row of each key, as the listing has it. `paths`: of each row.
    RowRecord(QHash<QString, int> index, std::vector<QString> paths)
        : listed_(true), index_(std::move(index)), paths_(std::move(paths)), files_(paths_.size()), looked_(paths_.size()), left_(paths_.size()) {}
    // Every row has been looked at.
    bool complete() const { return listed_ && left_.load() == 0; }
    void set(std::size_t row, const glancelot::SeenFile& file) {
        const std::scoped_lock lock(mutex_);
        if (looked_[row]) return;
        looked_[row] = true; files_[row] = file;
        --left_;
    }
    // Looks at the rows that nobody has looked at yet. Worker only.
    void fill(std::stop_token stop) {
        for (std::size_t row = 0; row < paths_.size() && !stop.stop_requested(); ++row) look(row);
    }
    // The file under this name, from the listing if there is one. Unknown if the listing has no such name. Worker only.
    glancelot::SeenFile find(const QString& path) {
        const QString key = fs_watch::key(path);
        if (!listed_) {
            {
                const std::scoped_lock lock(mutex_);
                if (const auto found = asked_.constFind(key); found != asked_.cend()) return *found;
            }
            const auto file = fs_watch::seenFile(fs_watch::probe(fs_watch::native(path)));
            const std::scoped_lock lock(mutex_);
            return asked_.contains(key) ? asked_.value(key) : *asked_.insert(key, file);
        }
        const int row = index_.value(key, -1);
        // Two names in a folder that tells case apart can share a key. Only the one that is recorded is known.
        if (row < 0 || std::size_t(row) >= paths_.size() || QDir::cleanPath(paths_[std::size_t(row)]) != QDir::cleanPath(path)) return {};
        return look(std::size_t(row));
    }
private:
    glancelot::SeenFile look(std::size_t row) {
        {
            const std::scoped_lock lock(mutex_);
            if (looked_[row]) return files_[row];
        }
        set(row, fs_watch::seenFile(fs_watch::probe(fs_watch::native(paths_[row])))); // without the lock: a drive can take long to answer
        const std::scoped_lock lock(mutex_);
        return files_[row];
    }
    const bool listed_{};
    const QHash<QString, int> index_{};
    const std::vector<QString> paths_{};
    std::mutex mutex_;
    std::vector<glancelot::SeenFile> files_;
    std::vector<bool> looked_;
    std::atomic<std::size_t> left_{};
    QHash<QString, glancelot::SeenFile> asked_;
};
}
