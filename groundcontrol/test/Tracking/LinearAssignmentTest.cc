#include "LinearAssignmentTest.h"

#include <QtCore/QRandomGenerator>
#include <QtTest/QTest>
#include <algorithm>
#include <limits>
#include <numeric>

#include "LinearAssignment.h"

void LinearAssignmentTest::_testBestTotalWins()
{
    // Taking the best pair first (0.9) would leave only 0.1 for the other row.
    const std::vector<int> expected = {1, 0};
    QCOMPARE(LinearAssignment::maximize({0.9, 0.8, 0.7, 0.1}, 2, 2), expected);
}

void LinearAssignmentTest::_testForbiddenPairs()
{
    QCOMPARE(LinearAssignment::maximize({0.0, 0.5, 0.0, 0.0, 0.4, 0.0}, 2, 3), std::vector<int>({1, -1}));
    QCOMPARE(LinearAssignment::maximize({0.0, 0.0, 0.6, 0.0, 0.0, 0.3}, 3, 2), std::vector<int>({-1, 0, 1}));
}

void LinearAssignmentTest::_testInvalidInput()
{
    QVERIFY(LinearAssignment::maximize({}, 0, 3).empty());
    QCOMPARE(LinearAssignment::maximize({}, 2, 0), std::vector<int>({-1, -1}));
    QCOMPARE(LinearAssignment::maximize({1.0}, 2, 2), std::vector<int>({-1, -1}));
    const double nan = std::numeric_limits<double>::quiet_NaN();
    QCOMPARE(LinearAssignment::maximize({nan}, 1, 1), std::vector<int>({-1}));
}

void LinearAssignmentTest::_testMatchesExhaustiveSearch()
{
    QRandomGenerator random(1);
    for (int run = 0; run < 300; ++run) {
        const int rowCount = random.bounded(1, 6);
        const int columnCount = random.bounded(1, 6);
        std::vector<double> scores(static_cast<size_t>(rowCount * columnCount));
        std::generate(scores.begin(), scores.end(),
                      [&random]() { return random.bounded(3) == 0 ? 0.0 : random.generateDouble(); });
        const auto score = [&](int row, int column) { return scores[static_cast<size_t>(row * columnCount + column)]; };

        // Columns beyond the matrix stand for "not assigned".
        std::vector<int> order(static_cast<size_t>(std::max(rowCount, columnCount)));
        std::iota(order.begin(), order.end(), 0);
        double best = 0.0;
        do {
            double total = 0.0;
            for (int row = 0; row < rowCount; ++row) {
                const int column = order[static_cast<size_t>(row)];
                total += column < columnCount ? score(row, column) : 0.0;
            }
            best = std::max(best, total);
        } while (std::next_permutation(order.begin(), order.end()));

        const std::vector<int> assignment = LinearAssignment::maximize(scores, rowCount, columnCount);
        QCOMPARE(static_cast<int>(assignment.size()), rowCount);
        std::vector<bool> used(static_cast<size_t>(columnCount), false);
        double total = 0.0;
        for (int row = 0; row < rowCount; ++row) {
            const int column = assignment[static_cast<size_t>(row)];
            if (column >= 0) {
                QVERIFY(!used[static_cast<size_t>(column)]);
                used[static_cast<size_t>(column)] = true;
                QVERIFY(score(row, column) > 0.0);
                total += score(row, column);
            }
        }
        QVERIFY2(std::abs(total - best) < 1e-9,
                 qPrintable(QStringLiteral("run %1: %2 < %3").arg(run).arg(total).arg(best)));
    }
}

UT_REGISTER_TEST_LIGHTWEIGHT(LinearAssignmentTest, TestLabel::Unit, TestLabel::Utilities)
