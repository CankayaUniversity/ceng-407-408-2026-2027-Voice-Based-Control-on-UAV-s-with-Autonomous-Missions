#pragma once

#include <QtCore/QList>
#include <QtCore/QRectF>
#include <QtCore/QtTypes>
#include <map>
#include <vector>

#include "BoxMotionFilter.h"
#include "TrackingParameters.h"
#include "TrackingTypes.h"

/// \brief Recognizes the objects of the previous frames and gives every object a permanent number.
///
/// Follows the idea of ByteTrack: predict where each object moves, match the predictions with the confident detections,
/// then use the uncertain detections for objects that are still missing. Only positions are compared, not pictures.
/// Not thread-safe.
class ObjectTracker
{
public:
    /// Forgets all objects. Numbers are not used again.
    void reset(const TrackingParameters& parameters = TrackingParameters());

    /// Processes the detections of one frame. timeMs is the time of the frame on a clock that never goes back.
    /// Returns the visible and the lost objects, ordered by number.
    QList<TrackedObject> update(const QList<Detection>& detections, qint64 timeMs);

private:
    struct Track
    {
        BoxMotionFilter motion;
        QRectF rect = {};  ///< Detected or predicted position in the current frame
        QRectF lastSeenRect = {};
        qint64 firstSeen = 0;
        qint64 lastSeen = 0;
        std::map<int, float> classScores = {};  ///< Decides the class if the model changes its mind
        int classId = -1;
        float confidence = 0.0f;
        int id = 0;  ///< 0 until the object is confirmed
        int hitCount = 0;
        bool lost = false;
        bool matched = false;
    };

    struct MatchingRound;

    void _predict(qint64 timeMs);
    void _match(const MatchingRound& round, const QList<Detection>& detections, std::vector<bool>& used, qint64 timeMs);
    void _discardDuplicates();
    void _confirmTracks(qint64 timeMs);
    void _addNewTracks(const QList<Detection>& detections, std::vector<bool>& used, qint64 timeMs);
    void _applyDetection(Track& track, const Detection& detection, qint64 timeMs);

    TrackingParameters _parameters;
    std::vector<Track> _tracks;
    qint64 _lastUpdate = 0;
    int _lastId = 0;
};
