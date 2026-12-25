#include "DetectionListModelTest.h"

#include <QtTest/QAbstractItemModelTester>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "DetectionListModel.h"

void DetectionListModelTest::_testRoles()
{
    DetectionListModel model;
    const QRectF rect(0.1, 0.2, 0.3, 0.4);
    model.setObjects({{3, 1, 0.75f, rect}, {5, 7, 0.5f, rect, true}},
                     {QStringLiteral("person"), QStringLiteral("car")});

    QCOMPARE(model.visibleCount(), 1);
    QCOMPARE(model.count(), 2);
    QCOMPARE(model.data(model.index(0), DetectionListModel::ObjectIdRole).toInt(), 3);
    QCOMPARE(model.data(model.index(0), DetectionListModel::LabelRole).toString(), QStringLiteral("car"));
    QCOMPARE(model.data(model.index(0), DetectionListModel::ConfidenceRole).toFloat(), 0.75f);
    QCOMPARE(model.data(model.index(0), DetectionListModel::BoundingBoxRole).toRectF(), rect);
    QCOMPARE(model.data(model.index(0), DetectionListModel::LostRole).toBool(), false);
    QCOMPARE(model.data(model.index(1), DetectionListModel::LostRole).toBool(), true);
    // A class without a name must not crash.
    QVERIFY(model.data(model.index(1), DetectionListModel::LabelRole).toString().isEmpty());
}

void DetectionListModelTest::_testObjectsKeepTheirRows()
{
    DetectionListModel model;
    const QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
    const QSignalSpy inserted(&model, &QAbstractItemModel::rowsInserted);
    const QSignalSpy removed(&model, &QAbstractItemModel::rowsRemoved);
    const QSignalSpy moved(&model, &QAbstractItemModel::rowsMoved);
    const QSignalSpy reset(&model, &QAbstractItemModel::modelReset);
    const QSignalSpy countChanged(&model, &DetectionListModel::countChanged);
    const auto show = [&model](std::initializer_list<int> ids, float confidence = 0.5f) {
        QList<TrackedObject> objects;
        for (const int id : ids) {
            objects.append({id, 0, confidence, QRectF(0, 0, 1, 1)});
        }
        model.setObjects(objects, {QStringLiteral("thing")});
    };
    const auto shownIds = [&model]() {
        QList<int> ids;
        for (int row = 0; row < model.rowCount(); ++row) {
            ids.append(model.data(model.index(row), DetectionListModel::ObjectIdRole).toInt());
        }
        return ids;
    };

    show({1, 2, 5});
    QCOMPARE(shownIds(), QList({1, 2, 5}));
    QCOMPARE(inserted.size(), 3);
    QCOMPARE(countChanged.size(), 1);

    // New values do not touch the rows.
    show({1, 2, 5}, 0.9f);
    QCOMPARE(model.data(model.index(2), DetectionListModel::ConfidenceRole).toFloat(), 0.9f);
    QCOMPARE(inserted.size(), 3);
    QCOMPARE(removed.size(), 0);
    QCOMPARE(countChanged.size(), 1);

    // Only the row of the forgotten object is removed.
    show({1, 5});
    QCOMPARE(shownIds(), QList({1, 5}));
    QCOMPARE(removed.size(), 1);
    QCOMPARE(removed.first().at(1).toInt(), 1);

    show({3, 5, 6});
    QCOMPARE(shownIds(), QList({3, 5, 6}));
    QCOMPARE(removed.size(), 2);
    QCOMPARE(inserted.size(), 5);

    show({});
    show({});
    QCOMPARE(model.count(), 0);
    QCOMPARE(countChanged.size(), 4);
    QCOMPARE(moved.size(), 0);
    QCOMPARE(reset.size(), 0);
}

UT_REGISTER_TEST_LIGHTWEIGHT(DetectionListModelTest, TestLabel::Unit, TestLabel::Utilities)
