#pragma once

#include "UnitTest.h"

class FramePreprocessorTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testPixelFormats_data();
    void _testPixelFormats();
    void _testColorSpaceAndRange_data();
    void _testColorSpaceAndRange();
    void _testRowPaddingIsIgnored_data();
    void _testRowPaddingIsIgnored();
    void _testOddSizes_data();
    void _testOddSizes();
    void _testChromaRoundedDown();
    void _testRotationAndMirroring_data();
    void _testRotationAndMirroring();
    void _testViewportCrop();
    void _testBilinearDownscale();
    void _testUnsupportedFormat_data();
    void _testUnsupportedFormat();
    void _testUnusableFrames();
    void _testTruncatedPlanes_data();
    void _testTruncatedPlanes();
    void _testBufferReuse();
};
