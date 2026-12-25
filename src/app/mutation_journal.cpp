#include "mutation_journal.hpp"

namespace glancelot::mutation_journal {
namespace {
class RealRecord final : public Record {
public:
    RealRecord(std::shared_ptr<journal::OperationJournal> journal, std::unique_ptr<journal::Operation> operation)
        : journal_(std::move(journal)), operation_(std::move(operation)) {}
    journal::Status intents(const std::vector<journal::ItemIntent>& batch) override { return operation_->recordIntents(batch); }
    journal::Status outcomes(const std::vector<journal::ItemOutcome>& batch) override { return operation_->recordOutcomes(batch); }
    journal::Status finish(journal::State state) override { return operation_->setState(state); }
private:
    std::shared_ptr<journal::OperationJournal> journal_;    // outlives the operation
    std::unique_ptr<journal::Operation> operation_;
};
class RealJournal final : public Journal {
public:
    explicit RealJournal(std::shared_ptr<journal::OperationJournal> journal) : journal_(std::move(journal)) {}
    bool readable() const override { return journal_ != nullptr; }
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
};
}
std::shared_ptr<Journal> adapt(std::shared_ptr<journal::OperationJournal> journal) { return std::make_shared<RealJournal>(std::move(journal)); }
}
