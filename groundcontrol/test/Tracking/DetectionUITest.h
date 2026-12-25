#pragma once

#include <QtCore/QTemporaryDir>

#include "QmlUITestBase.h"
#include "TrackingTypes.h"

class DetectionController;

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
    void _testPanel();
    void _testSelection_data();
    void _testSelection();
    void _testPanelLayout_data();
    void _testPanelLayout();
    void _testPanelMatchesTaskList_data();
    void _testPanelMatchesTaskList();

private:
    /// Starts the user interface and switches detection on, without any video. Check for failures afterwards.
    void _startDetection();

    /// Waits until the animated size of the panel is final.
    bool _waitForPanel() const;

    /// Replaces the results of the detector.
    void _showObjects(const QList<TrackedObject>& objects);

    DetectionController* _controller() const;

    QTemporaryDir _modelDirectory;
    QByteArray _previousModelDirectory;
};
