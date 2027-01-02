// GATE-HERMETIC: proves that tests/budget_assert.hpp fails a missed budget in strict mode and only warns in advisory
// mode. cmake/BudgetSelfTest.cmake registers this program once per mode; the strict one is expected to fail.
#include "budget_assert.hpp"

#include <QCoreApplication>
#include <QRegularExpression>
#include <QStringList>

#include <cstdio>

class BudgetAssertSelfTest : public QObject {
    Q_OBJECT
public:
    QStringList failed, continued;
private slots:
    void metBudget() {
        const int elapsed = 1, limit = 2;
        GLANCELOT_BUDGET_VERIFY(elapsed < limit);
        GLANCELOT_BUDGET_VERIFY2(elapsed < limit, "met");
        continued << "metBudget";
    }
    void missedBudget() {
        const int elapsed = 2, limit = 1;
        expectWarning("timing budget");
        GLANCELOT_BUDGET_VERIFY(elapsed < limit);
        continued << "missedBudget";
    }
    void missedBudgetWithMessage() {
        const int elapsed = 2, limit = 1;
        expectWarning("2 ms");
        GLANCELOT_BUDGET_VERIFY2(elapsed < limit, "2 ms");
        continued << "missedBudgetWithMessage";
    }
    void cleanup() {
        if (QTest::currentTestFailed()) failed << QTest::currentTestFunction();
    }

private:
    // In advisory mode QTest fails the function if the warning doesn't come. It also keeps an expected warning out of
    // the result file, so scripts/ci/ctest_report.py doesn't report it as a missed budget of the suite.
    static void expectWarning(const char* message) {
        if (glancelot::test::budgetAdvisory())
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression(
                QStringLiteral("^BUDGET-ADVISORY .+: missed elapsed < limit \\(%1\\)$").arg(QLatin1String(message))));
    }
};

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    BudgetAssertSelfTest test;
    const int result = QTest::qExec(&test, argc, argv);
    if (glancelot::test::budgetAdvisory()) return result;
    // CTest expects the strict run to fail, so it must fail for the right reason only: both missed budgets, and nothing
    // else, failed and stopped their function. Anything else returns 0, which CTest then counts as a failure.
    const bool right = test.failed == QStringList{"missedBudget", "missedBudgetWithMessage"}
        && test.continued == QStringList{"metBudget"};
    if (!right) std::fprintf(stderr, "Strict mode did not fail exactly the missed budgets.\n");
    return right ? 1 : 0;
}

#include "budget_assert_selftest.moc"
