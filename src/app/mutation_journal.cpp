#include "mutation_journal.hpp"
#include "copy_safety.hpp"
#include "operation_journal_internal.hpp"
#include <QFileInfo>
#include <QStorageInfo>
#include <algorithm>
#include <set>
#include <vector>

namespace glancelot::mutation_journal {
namespace {
class RealRecord final : public Record {
public:
    RealRecord(std::shared_ptr<journal::OperationJournal> journal, std::unique_ptr<journal::Operation> operation)
        : journal_(std::move(journal)), operation_(std::move(operation)) {}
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
    bool replaceInPlace(const journal::ItemIntent& intent, QString* error, bool* originalDisplaced) override {
        if (originalDisplaced) *originalDisplaced = false;
        const auto recorded = std::find_if(batch_.begin(), batch_.end(), [&](const journal::ItemIntent& i) { return i.index == intent.index; });
        const bool same = recorded != batch_.end() && recorded->target == intent.target && recorded->partialPath == intent.partialPath
            && recorded->backupPath == intent.backupPath;
        if (!same || sealed_.erase(intent.index) == 0) {
            if (error) *error = QStringLiteral("the item isn't sealed, so its file isn't replaced");
            return false;
        }
        return mutation_journal::replaceInPlace(*operation_, *recorded, error, originalDisplaced);
    }
private:
    std::vector<journal::ItemIntent> batch_;                // the last one that became durable
    std::set<quint32> sealed_;                              // of that batch, and not replaced yet
    std::shared_ptr<journal::OperationJournal> journal_;    // outlives the operation
    std::unique_ptr<journal::Operation> operation_;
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
        return std::make_unique<RealRecord>(journal_, std::move(operation));
    }
private:
    static journal::Status unusable() { return {journal::Code::Unwritable, QStringLiteral("the journal folder can't be used")}; }
    std::shared_ptr<journal::OperationJournal> journal_;
    QString directory_;
};
}
bool replaceInPlace(journal::Operation& operation, const journal::ItemIntent& intent, QString* error, bool* originalDisplaced) {
    // Nothing had the name when it was recorded. What another program put there since isn't ours to replace.
    if (intent.backupPath.isEmpty()) return copy_safety::placeNewFile(intent.partialPath, intent.target, error);
    QString why;
    const bool replaced = copy_safety::replaceFileAtomically(intent.partialPath, intent.target, &why, originalDisplaced, intent.backupPath);
    if (error) *error = why;
    if (!replaced) return false;
    if (!why.isEmpty()) return true; // the drive didn't save the new file, so the original stays where it is
    (void)operation.removeBackup(intent.index); // a file it leaves is another program's version, which recordOutcomes records as held
    return true;
}
std::shared_ptr<Journal> adapt(std::shared_ptr<journal::OperationJournal> journal, const QString& directory) {
    return std::make_shared<RealJournal>(std::move(journal), directory);
}
}
