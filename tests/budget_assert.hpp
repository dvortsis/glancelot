#pragma once
// Timing-budget assertions for the budget-labelled suites (cmake/TestLabels.cmake, AGENTS.md "Budget tests").
// They are strict by default, which is what the authoritative gate runs. Hosted CI runners (shared vCPUs, no GPU)
// set GLANCELOT_BUDGET_ADVISORY=1: a missed timing budget is then a warning, while every functional assertion in
// the same suites still fails the run. Use these only for wall-clock comparisons, never for behaviour.
#include <QtGlobal>
#include <QtTest/QTest>

namespace glancelot::test {
inline bool budgetAdvisory() { return qEnvironmentVariableIntValue("GLANCELOT_BUDGET_ADVISORY") == 1; }
}

#define GLANCELOT_BUDGET_VERIFY2(condition, message)                                                          \
    do {                                                                                                     \
        if (!(condition)) {                                                                                  \
            if (glancelot::test::budgetAdvisory())                                                           \
                qWarning("BUDGET-ADVISORY %s:%d: missed %s (%s)", __FILE__, __LINE__, #condition, message); \
            else                                                                                             \
                QVERIFY2(condition, message);                                                                \
        }                                                                                                    \
    } while (false)
#define GLANCELOT_BUDGET_VERIFY(condition) GLANCELOT_BUDGET_VERIFY2(condition, "timing budget")
