#pragma once

#include "QmlUITestBase.h"

/// The Fly View of a build without object detection.
class DetectionDisabledUITest : public QmlUITestBase
{
    Q_OBJECT

private slots:
    void _testNothingIsCreated();
};
