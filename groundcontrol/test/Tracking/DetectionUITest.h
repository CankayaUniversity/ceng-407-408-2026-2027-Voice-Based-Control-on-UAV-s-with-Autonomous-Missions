#pragma once

#include <QtCore/QTemporaryDir>
#include <QtCore/QTimer>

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
    void _testTrackNeedsFollowableClass();
    void _testTracking();
    void _testTrackingDialogConditions();
    void _testStopWithOpenDialog();
    void _testClosingEndsTracking();
    void _testVoiceTracking();
    void _testVoiceTrackingEnds_data();
    void _testVoiceTrackingEnds();
    void _testVoiceTrackingFails_data();
    void _testVoiceTrackingFails();
    void _testVoiceDetection();
    void _testVoiceSequence();

private:
    /// Starts the user interface and switches detection on, without any video. Check for failures afterwards.
    void _startDetection();

    /// Waits until the animated size of the panel is final.
    bool _waitForPanel() const;

    /// Replaces the results of the detector.
    void _showObjects(const QList<TrackedObject>& objects);

    /// Starts detection with a visible, selected person (number 2) and a vehicle that is ready to follow it. Check for
    /// failures afterwards.
    void _prepareTracking();

    /// Confirms the dialog and waits until the vehicle follows the person. Check for failures afterwards.
    void _startTracking();

    /// Shows an object again and again, like detection does.
    void _showVideo(const TrackedObject& object, const QStringList& labels);

    /// Processes a sentence like the result of speech recognition, and waits for the dialog. Check for failures
    /// afterwards.
    void _say(const QString& sentence);

    /// Clicks a button of the open dialog that is only known by its text.
    void _clickDialogButton(const QString& text);

    DetectionController* _controller() const;

    QTemporaryDir _modelDirectory;
    QByteArray _previousModelDirectory;
    QTimer _videoTimer;
    QPointer<MockLink> _mockLink;
    Vehicle* _vehicle = nullptr;
};
