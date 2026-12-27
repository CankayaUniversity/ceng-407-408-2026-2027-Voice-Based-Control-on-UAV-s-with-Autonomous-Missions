#pragma once

#include "UnitTest.h"

class TrackingModelResolverTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testFindsModelAndLabels();
    void _testDirectoryPriority();
    void _testNoModel();
    void _testBrokenModelIsNotSkipped();
    void _testLabelFile_data();
    void _testLabelFile();
    void _testSearchDirectories();
};
