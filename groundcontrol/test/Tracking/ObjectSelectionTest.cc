#include "ObjectSelectionTest.h"

#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "ObjectSelection.h"

using State = ObjectSelection::State;

namespace {

const QStringList kLabels = {QStringLiteral("person"), QStringLiteral("car")};

TrackedObject car(int id, double x, bool lost = false)
{
    return {id, 1, 0.8f, QRectF(x, 0.4, 0.1, 0.1), lost};
}

}  // namespace

void ObjectSelectionTest::_testToggle()
{
    ObjectSelection selection;
    const QSignalSpy changed(&selection, &ObjectSelection::changed);
    selection.setObjects({car(1, 0.1), car(2, 0.5)}, kLabels);
    QCOMPARE(selection.state(), State::None);
    QCOMPARE(selection.objectId(), 0);
    QVERIFY(selection.label().isEmpty());
    QCOMPARE(changed.size(), 0);

    selection.toggle(1);
    QCOMPARE(selection.objectId(), 1);
    QCOMPARE(selection.state(), State::Visible);
    QCOMPARE(selection.label(), QStringLiteral("car"));
    QCOMPARE(selection.boundingBox(), car(1, 0.1).rect);

    // Only one object can be selected.
    selection.toggle(2);
    QCOMPARE(selection.objectId(), 2);
    selection.toggle(2);
    QCOMPARE(selection.state(), State::None);
    QCOMPARE(changed.size(), 3);

    selection.toggle(1);
    selection.clear();
    QCOMPARE(selection.state(), State::None);
    selection.clear();
    QCOMPARE(changed.size(), 5);
}

void ObjectSelectionTest::_testFollowsNumber()
{
    ObjectSelection selection;
    selection.setObjects({car(1, 0.1), car(2, 0.5)}, kLabels);
    selection.toggle(2);
    const QSignalSpy changed(&selection, &ObjectSelection::changed);

    // Object 2 moves to another row and to the old position of object 1.
    selection.setObjects({car(2, 0.1), car(3, 0.5)}, kLabels);
    QCOMPARE(selection.objectId(), 2);
    QCOMPARE(selection.boundingBox(), car(2, 0.1).rect);
    QCOMPARE(changed.size(), 1);

    // Reported for every frame, so that a follower notices missing updates.
    selection.setObjects({car(2, 0.1), car(3, 0.5)}, kLabels);
    QCOMPARE(changed.size(), 2);
}

void ObjectSelectionTest::_testLostObject()
{
    ObjectSelection selection;
    selection.setObjects({car(1, 0.1), car(2, 0.5)}, kLabels);
    selection.toggle(1);

    selection.setObjects({car(1, 0.1, true), car(2, 0.1)}, kLabels);
    QCOMPARE(selection.objectId(), 1);
    QCOMPARE(selection.state(), State::Lost);
    QCOMPARE(selection.label(), QStringLiteral("car"));

    selection.setObjects({car(1, 0.2), car(2, 0.1)}, kLabels);
    QCOMPARE(selection.state(), State::Visible);

    // Forgotten: nothing else is selected instead, not even an object at the same place.
    const QSignalSpy changed(&selection, &ObjectSelection::changed);
    selection.setObjects({car(2, 0.2)}, kLabels);
    QCOMPARE(selection.state(), State::None);
    QCOMPARE(selection.objectId(), 0);
    QVERIFY(selection.boundingBox().isNull());
    selection.setObjects({car(2, 0.2)}, kLabels);
    QCOMPARE(changed.size(), 1);
}

void ObjectSelectionTest::_testUnknownObject()
{
    // The user may press a card at the moment it disappears.
    ObjectSelection selection;
    selection.setObjects({car(1, 0.1)}, kLabels);
    selection.toggle(1);
    selection.toggle(7);
    QCOMPARE(selection.objectId(), 1);
    selection.toggle(0);
    QCOMPARE(selection.objectId(), 1);
}

UT_REGISTER_TEST_LIGHTWEIGHT(ObjectSelectionTest, TestLabel::Unit, TestLabel::Utilities)
