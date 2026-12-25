#pragma once

#include <QtCore/QTemporaryDir>

#include "QmlUITestBase.h"

/// Object detection button and boxes in the complete Fly View.
class DetectionUITest : public QmlUITestBase
{
    Q_OBJECT

private slots:
    void init() override;
    void cleanup() override;

    void _testButton();
    void _testButtonNeedsVideo();
    void _testBoxesFollowVideo_data();
    void _testBoxesFollowVideo();
    void _testBoxesFollowLargeVideo();

private:
    QTemporaryDir _modelDirectory;
    QByteArray _previousModelDirectory;
};
