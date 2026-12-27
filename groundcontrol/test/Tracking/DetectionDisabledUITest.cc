#include "DetectionDisabledUITest.h"

#include <QtQml/QQmlApplicationEngine>
#include <QtQuick/QQuickItem>
#include <QtTest/QTest>

#include "DetectionController.h"
#include "FollowVehicle.h"
#include "TargetFollower.h"

UT_REGISTER_TEST(DetectionDisabledUITest, TestLabel::Integration)

void DetectionDisabledUITest::_testNothingIsCreated()
{
    startUI();
    if (QTest::currentTestFailed()) {
        return;
    }
    auto* const controller = _engine->singletonInstance<DetectionController*>("QGC", "DetectionController");
    QVERIFY(controller);
    QVERIFY(!DetectionController::supported());
    QVERIFY(!controller->follower());

    // No item of the module, visible or not. The type name of an item contains the name of its file.
    QList<QQuickItem*> pending = {_rootItem};
    while (!pending.isEmpty()) {
        const QQuickItem* const item = pending.takeLast();
        const QByteArray type = item->metaObject()->className();
        QVERIFY2(!type.startsWith("Detect") && !type.startsWith("Follow"), type.constData());
        pending.append(item->childItems());
    }
}
