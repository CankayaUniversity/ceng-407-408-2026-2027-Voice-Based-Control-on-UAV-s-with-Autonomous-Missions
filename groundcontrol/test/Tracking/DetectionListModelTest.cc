#include "DetectionListModelTest.h"

#include <QtTest/QAbstractItemModelTester>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "DetectionListModel.h"

void DetectionListModelTest::_testRoles()
{
    DetectionListModel model;
    const QRectF rect(0.1, 0.2, 0.3, 0.4);
    model.setDetections({{1, 0.75f, rect}, {7, 0.5f, rect}}, {QStringLiteral("person"), QStringLiteral("car")});

    QCOMPARE(model.count(), 2);
    QCOMPARE(model.data(model.index(0), DetectionListModel::LabelRole).toString(), QStringLiteral("car"));
    QCOMPARE(model.data(model.index(0), DetectionListModel::ConfidenceRole).toFloat(), 0.75f);
    QCOMPARE(model.data(model.index(0), DetectionListModel::BoundingBoxRole).toRectF(), rect);
    // A class without a name must not crash.
    QVERIFY(model.data(model.index(1), DetectionListModel::LabelRole).toString().isEmpty());
}

void DetectionListModelTest::_testUpdatesReuseRows()
{
    DetectionListModel model;
    const QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
    const QSignalSpy inserted(&model, &QAbstractItemModel::rowsInserted);
    const QSignalSpy removed(&model, &QAbstractItemModel::rowsRemoved);
    const QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
    const QSignalSpy reset(&model, &QAbstractItemModel::modelReset);
    const QSignalSpy countChanged(&model, &DetectionListModel::countChanged);
    const QStringList labels = {QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")};
    const auto detections = [](std::initializer_list<int> classIds) {
        QList<Detection> list;
        for (const int classId : classIds) {
            list.append({classId, 0.5f, QRectF(0, 0, 1, 1)});
        }
        return list;
    };
    const auto shownLabels = [&model]() {
        QString text;
        for (int row = 0; row < model.rowCount(); ++row) {
            text += model.data(model.index(row), DetectionListModel::LabelRole).toString();
        }
        return text;
    };

    model.setDetections(detections({0, 1}), labels);
    QCOMPARE(shownLabels(), QStringLiteral("ab"));
    QCOMPARE(inserted.size(), 1);

    model.setDetections(detections({2, 0}), labels);
    QCOMPARE(shownLabels(), QStringLiteral("ca"));
    QCOMPARE(inserted.size(), 1);
    QCOMPARE(countChanged.size(), 1);
    QCOMPARE(changed.size(), 1);

    model.setDetections(detections({1, 2, 0}), labels);
    QCOMPARE(shownLabels(), QStringLiteral("bca"));
    QCOMPARE(inserted.size(), 2);

    model.setDetections(detections({0}), labels);
    QCOMPARE(shownLabels(), QStringLiteral("a"));
    QCOMPARE(removed.size(), 1);

    model.setDetections({}, labels);
    model.setDetections({}, labels);
    QCOMPARE(model.count(), 0);
    QCOMPARE(countChanged.size(), 4);
    QCOMPARE(reset.size(), 0);
}

UT_REGISTER_TEST_LIGHTWEIGHT(DetectionListModelTest, TestLabel::Unit, TestLabel::Utilities)
