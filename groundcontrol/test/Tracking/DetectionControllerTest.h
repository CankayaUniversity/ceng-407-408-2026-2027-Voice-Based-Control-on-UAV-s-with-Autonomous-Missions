#pragma once

#include "UnitTest.h"

class DetectionControllerTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testDetectsObjectsInVideo();
    void _testSelection();
    void _testVideoSinkIsReplaced();
    void _testErrorTexts_data();
    void _testErrorTexts();
    void _testUnreadableVideo_data();
    void _testUnreadableVideo();
};
