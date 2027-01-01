#include "mutation_journal.hpp"
#include "copy_safety.hpp"
#include "operation_journal_internal.hpp"
#include "../core/system_path.hpp"
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QScopeGuard>
#include <QStorageInfo>
#include <QThread>
#include <algorithm>
#include <set>
#include <utility>
#include <vector>

namespace glancelot::mutation_journal {
namespace {
// Waits for another program, each time a little longer, and `most` milliseconds in all.
class Patience {
public:
    Patience(const std::stop_token& stop, int most) : stop_(stop), most_(most) {}
    bool waits() {                                          // false when it is over
        if (!waited_.isValid()) waited_.start();
        const qint64 left = most_ - waited_.elapsed();
        if (left <= 0 || stop_.stop_requested()) return false;
        QThread::msleep((std::min)(pause_, (unsigned long)(left)));
        pause_ = (std::min)(pause_ * 2, 100ul);
        return true;
    }
    int left() const { return waited_.isValid() ? int((std::max<qint64>)(0, most_ - waited_.elapsed())) : most_; }
private:
    const std::stop_token stop_;
    const int most_;
    QElapsedTimer waited_;
    unsigned long pause_{5};
};
journal::Status removeBackup(journal::Operation& operation, quint32 index, Patience& patience) {
    for (;;) {
        journal::Status status = operation.removeBackup(index);
        if (status.code != journal::Code::Busy || !patience.waits()) return status;
    }
}
class RealRecord final : public Record {
public:
    RealRecord(std::shared_ptr<journal::OperationJournal> journal, std::unique_ptr<journal::Operation> operation, const QString& directory)
        : journal_(std::move(journal)), operation_(std::move(operation)), directory_(directory) {}
    journal::Status intents(const std::vector<journal::ItemIntent>& batch) override {
        batch_.clear();
        sealed_.clear();
        const journal::Status status = operation_->recordIntents(batch);
        if (status.code == journal::Code::Ok) batch_ = batch;
        return status;
    }
    journal::Status outcomes(const std::vector<journal::ItemOutcome>& batch) override {
        for (const journal::ItemOutcome& outcome : batch) sealed_.erase(outcome.index);
        return operation_->recordOutcomes(batch);
    }
    journal::Status finish(journal::State state) override {
        sealed_.clear();
        return operation_->setState(state);
    }
    QString preimagePathFor(quint32 index) const override { return operation_->preimagePathFor(index); }
    journal::Status seal(quint32 index) override {
        const journal::Status status = operation_->sealPreimage(index);
        if (status.code == journal::Code::Ok) sealed_.insert(index);
        return status;
    }
    bool replaceInPlace(const journal::ItemIntent& intent, QString* error, bool* originalDisplaced, const std::stop_token& stop) override {
        if (originalDisplaced) *originalDisplaced = false;
        const auto recorded = std::find_if(batch_.begin(), batch_.end(), [&](const journal::ItemIntent& i) { return i.index == intent.index; });
        const bool same = recorded != batch_.end() && recorded->target == intent.target && recorded->partialPath == intent.partialPath
            && recorded->backupPath == intent.backupPath;
        if (!same || sealed_.erase(intent.index) == 0) {
            if (error) *error = QStringLiteral("the item isn't sealed, so its file isn't replaced");
            return false;
        }
        int patience = (std::min)(patience_, copy_safety::patienceMs.load());
        const int before = patience;
        const bool replaced = mutation_journal::replaceInPlace(*operation_, *recorded, error, originalDisplaced, stop, &patience);
        patience_ -= before - patience;
        return replaced;
    }
    journal::Status removeHeld(const journal::ItemIntent& intent, const std::stop_token& stop) override {
        const int before = (std::min)(patience_, copy_safety::patienceMs.load());
        Patience patience(stop, before);
        journal::Status status = removeBackup(*operation_, intent.index, patience);
        patience_ -= before - patience.left();
        return status;
    }
    std::vector<KeptCopy> keptCopies(QSet<quint64>& seen) const override {
        const quint64 own = id().value;
        bool news = false;
        for (QDirIterator it(directory_, {QStringLiteral("op-*.gjl")}, QDir::Files | QDir::Hidden); !news && it.hasNext();) {
            bool ok = false;
            const quint64 one = QStringView(QFileInfo(it.next()).completeBaseName()).sliced(3).toULongLong(&ok, 16);
            news = ok && one != own && !seen.contains(one);
        }
        std::vector<KeptCopy> kept;
        if (!news) return kept;
        for (const journal::OperationSummary& operation : journal_->list(std::size_t(-1))) {
            // One that runs, or that nobody has checked after a crash, may say something else later.
            if (operation.id.value == own || operation.inUse || seen.contains(operation.id.value) || (!journal::detail::terminal(operation.state) && !operation.reconciled)) continue;
            bool whole = true;
            std::vector<KeptCopy> found;
            if (operation.header.kind == journal::Kind::SidecarWrite && operation.heldBackups > 0) {
                for (quint32 first = 0;;) {
                    journal::Status status;
                    const auto page = journal_->items(operation.id, first, journal::kMaxIntentBatch, &status);
                    whole = status.code != journal::Code::Busy;
                    if (page.empty() || !whole) break;
                    first = page.back().intent.index + 1;
                    for (const auto& item : page)
                        if (item.outcome && item.outcome->outcome == journal::Outcome::Failed && !item.intent.backupPath.isEmpty())
                            found.push_back({operation.id, item.intent.index, item.intent.target, item.intent.backupPath});
                }
            }
            if (!whole) continue;                                   // the next call reads it again
            seen.insert(operation.id.value);
            kept.insert(kept.end(), found.begin(), found.end());
        }
        return kept;
    }
    journal::Status release(const KeptCopy& copy, const QByteArray& sha256) override { return journal_->releaseBackup(copy.operation, copy.index, sha256); }
    journal::OperationId id() const override { return operation_->id(); }
private:
    std::vector<journal::ItemIntent> batch_;                // the last one that became durable
    std::set<quint32> sealed_;                              // of that batch, and not replaced yet
    int patience_{5 * copy_safety::patienceMs.load()};      // for a folder where every file is in use
    std::shared_ptr<journal::OperationJournal> journal_;    // outlives the operation
    std::unique_ptr<journal::Operation> operation_;
    const QString directory_;
};
class RealJournal final : public Journal {
public:
    RealJournal(std::shared_ptr<journal::OperationJournal> journal, const QString& directory) : journal_(std::move(journal)), directory_(directory) {}
    QString reason(const journal::Status& refusal) const override {
        if (refusal.code == journal::Code::LimitExceeded)
            return refusal.detail == QLatin1String(journal::detail::kTooLarge) ? QStringLiteral("too-large") : QStringLiteral("journal-full");
        // A write that failed says little more than that. What room is left tells a full disk from a folder that can't be written.
        const QStorageInfo volume(directory_);
        return volume.isValid() && volume.isReady() && !volume.isReadOnly() && volume.bytesAvailable() < detail::leastRoom.load() ? QStringLiteral("disk-full") : QStringLiteral("folder");
    }
    copy_safety::Unnamed unnamedNow() const override {
        return [directory = directory_, usable = journal_ != nullptr](const QStringList& files, const std::stop_token& stop) {
            if (usable) return journal::detail::unnamedFiles(directory, files, stop);
            // A folder that is there and can't be opened may hold records. Without a folder there never were any.
            return QFileInfo::exists(directory) ? QStringList() : files;
        };
    }
    journal::Status probe() override { return journal_ ? journal_->probe() : unusable(); }
    std::unique_ptr<Record> begin(const journal::OperationHeader& header, journal::Status* status) override {
        if (!journal_) { if (status) *status = unusable(); return nullptr; }
        auto operation = journal_->begin(header, status);
        if (!operation) return nullptr;
        return std::make_unique<RealRecord>(journal_, std::move(operation), directory_);
    }
private:
    static journal::Status unusable() { return {journal::Code::Unwritable, QStringLiteral("the journal folder can't be used")}; }
    std::shared_ptr<journal::OperationJournal> journal_;
    QString directory_;
};
}
namespace {
// Another program has the file open and doesn't let it be renamed. Only Windows knows this.
bool heldOpen([[maybe_unused]] const QString& path) {
#ifdef Q_OS_WIN
    const HANDLE handle = CreateFileW(glancelot::detail::systemPath(assets::detail::nativePath(path)).c_str(), DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                      nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle == INVALID_HANDLE_VALUE) { const DWORD code = GetLastError(); return code == ERROR_SHARING_VIOLATION || code == ERROR_LOCK_VIOLATION; }
    CloseHandle(handle);
#endif
    return false;
}
}
bool replaceInPlace(journal::Operation& operation, const journal::ItemIntent& intent, QString* error, bool* originalDisplaced, const std::stop_token& stop, int* patience) {
    // Nothing had the name when it was recorded. What another program put there since isn't ours to replace.
    if (intent.backupPath.isEmpty()) return copy_safety::placeNewFile(intent.partialPath, intent.target, error);
    Patience scanner(stop, patience ? *patience : copy_safety::patienceMs.load());
    const auto counted = qScopeGuard([&] { if (patience) *patience = scanner.left(); });
    QString why, first;                      // `first`: why it is tried once more, which says more than what comes of that
    bool replaced = false, away = false;
    bool again = true;                       // one more attempt, for a file that was closed before heldOpen() could ask
    for (;;) {
        why.clear();
        away = false;
        replaced = copy_safety::replaceFileAtomically(intent.partialPath, intent.target, &why, &away, intent.backupPath);
        if (replaced || away) break;
        if (heldOpen(intent.target) || heldOpen(intent.partialPath)) {
            if (!scanner.waits()) break;
            again = true;
        } else if (std::exchange(again, false)) {
            first = why;
        } else {
            why = first;
            break;
        }
        // Whoever had it open may have saved it. So it is tried again only while it is the file that was sealed.
        if (!isStill(intent.source)) break;
    }
    if (error) *error = why;
    if (originalDisplaced) *originalDisplaced = away;
    if (!replaced) return false;
    if (!why.isEmpty()) return true; // the new file isn't confirmed, so the original stays where it is
    // A file that this leaves is another program's version or still in use. recordOutcomes records it as held.
    removeBackup(operation, intent.index, scanner);
    return true;
}
std::shared_ptr<Journal> adapt(std::shared_ptr<journal::OperationJournal> journal, const QString& directory) {
    return std::make_shared<RealJournal>(std::move(journal), directory);
}
}
