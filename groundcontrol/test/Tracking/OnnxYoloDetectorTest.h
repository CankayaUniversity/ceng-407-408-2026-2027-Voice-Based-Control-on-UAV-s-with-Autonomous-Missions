#pragma once

#include "UnitTest.h"

class OnnxYoloDetectorTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testLoadAndInfer();
    void _testNotLoaded();
    void _testWrongInputSize();
    void _testUnreadableModel_data();
    void _testUnreadableModel();
    void _testUnsupportedModel_data();
    void _testUnsupportedModel();
    void _testClassCountMismatch();
    void _testFailedLoadReplacesModel();
    void _testGpu();
    void _testRealModel();
};
