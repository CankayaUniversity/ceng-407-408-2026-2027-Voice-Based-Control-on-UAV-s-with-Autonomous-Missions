#include "ObjectTracker.h"

#include <algorithm>

#include "LinearAssignment.h"
#include "NonMaxSuppression.h"

namespace {

enum class TrackGroup
{
    Recent,  ///< Numbered and not lost
    Lost,
    New,     ///< Not numbered yet
};

/// Boxes of different classes with at least this overlap are the same object, e.g. a car that is also seen as a truck.
constexpr double kSameObjectOverlap = 0.7;

/// Enlarged boxes only match if neither side differs by more than this factor.
constexpr double kMaxSizeRatio = 2.0;

/// Weight of the older class scores after each frame.
constexpr float kClassScoreDecay = 0.95f;

QRectF enlarged(const QRectF& rect, double factor)
{
    const double dx = factor * rect.width();
    const double dy = factor * rect.height();
    return rect.adjusted(-dx, -dy, dx, dy);
}

bool haveSimilarSize(const QRectF& a, const QRectF& b)
{
    const auto similar = [](double x, double y) { return x <= kMaxSizeRatio * y && y <= kMaxSizeRatio * x; };
    return similar(a.width(), b.width()) && similar(a.height(), b.height());
}

}  // namespace

struct ObjectTracker::MatchingRound
{
    TrackGroup group;
    bool highConfidence;
    bool sameClass;
    double enlargement;  ///< Added to each side, relative to the box. Finds objects that moved further than their size.
    double minOverlap;   ///< Intersection over union
    bool fromLastSeen = false;  ///< Compare with the last detected position instead of the predicted one
};

void ObjectTracker::reset(const TrackingParameters& parameters)
{
    _parameters = parameters;
    _tracks.clear();
}

QList<TrackedObject> ObjectTracker::update(const QList<Detection>& detections, qint64 timeMs)
{
    // Reliable matches come first. Lost objects come after the visible ones, so that they cannot take their boxes.
    static constexpr MatchingRound kRounds[] = {
        {TrackGroup::Recent, true, true, 0.0, 0.2},
        {TrackGroup::Recent, false, true, 0.0, 0.5},
        {TrackGroup::Recent, true, false, 0.0, kSameObjectOverlap},
        {TrackGroup::Lost, true, true, 0.0, 0.2},
        {TrackGroup::Recent, true, true, 0.5, 0.1},
        {TrackGroup::Recent, true, true, 0.5, 0.1, true},  // The object has suddenly changed its direction.
        {TrackGroup::Lost, true, true, 0.25, 0.1},
        {TrackGroup::New, true, true, 0.5, 0.1},
    };

    _predict(timeMs);
    std::vector<bool> used(static_cast<size_t>(detections.size()), false);
    for (const MatchingRound& round : kRounds) {
        _match(round, detections, used, timeMs);
    }

    // An unconfirmed object must be detected in every frame. This removes most false detections.
    _discardDuplicates();
    std::erase_if(_tracks, [](const Track& track) { return track.id == 0 && !track.matched; });
    _addNewTracks(detections, used, timeMs);
    _confirmTracks(timeMs);

    QList<TrackedObject> objects;
    for (Track& track : _tracks) {
        track.lost = !track.matched && timeMs - track.lastSeen > _parameters.coastingTimeMs;
        if (track.id > 0) {
            objects.append(
                {track.id, track.classId, track.confidence, track.rect.intersected(QRectF(0, 0, 1, 1)), track.lost});
        }
    }
    std::sort(objects.begin(), objects.end(),
              [](const TrackedObject& a, const TrackedObject& b) { return a.id < b.id; });
    return objects;
}

void ObjectTracker::_predict(qint64 timeMs)
{
    std::erase_if(_tracks, [&](const Track& track) { return timeMs - track.lastSeen > _parameters.lostTimeoutMs; });
    const double seconds = static_cast<double>(timeMs - _lastUpdate) / 1000.0;
    _lastUpdate = timeMs;
    for (Track& track : _tracks) {
        track.motion.predict(seconds);
        track.rect = track.motion.rect();
        track.matched = false;
    }
}

void ObjectTracker::_match(const MatchingRound& round, const QList<Detection>& detections, std::vector<bool>& used,
                           qint64 timeMs)
{
    std::vector<Track*> tracks;
    for (Track& track : _tracks) {
        const TrackGroup group = track.id == 0 ? TrackGroup::New : (track.lost ? TrackGroup::Lost : TrackGroup::Recent);
        if (!track.matched && group == round.group) {
            tracks.push_back(&track);
        }
    }
    std::vector<qsizetype> candidates;
    for (qsizetype i = 0; i < detections.size(); ++i) {
        const float confidence = detections[i].confidence;
        const bool high = confidence >= _parameters.highConfidence;
        if (!used[static_cast<size_t>(i)] && high == round.highConfidence && confidence >= _parameters.lowConfidence) {
            candidates.push_back(i);
        }
    }
    if (tracks.empty() || candidates.empty()) {
        return;
    }

    std::vector<double> scores;
    scores.reserve(tracks.size() * candidates.size());
    for (const Track* const track : tracks) {
        const QRectF& expected = round.fromLastSeen ? track->lastSeenRect : track->rect;
        for (const qsizetype candidate : candidates) {
            const Detection& detection = detections[candidate];
            double overlap = 0.0;
            if ((!round.sameClass || detection.classId == track->classId) &&
                (round.enlargement <= 0.0 || haveSimilarSize(expected, detection.rect))) {
                overlap = NonMaxSuppression::intersectionOverUnion(enlarged(expected, round.enlargement),
                                                                   enlarged(detection.rect, round.enlargement));
            }
            scores.push_back(overlap >= round.minOverlap ? overlap : 0.0);
        }
    }

    const std::vector<int> assignment =
        LinearAssignment::maximize(scores, static_cast<int>(tracks.size()), static_cast<int>(candidates.size()));
    for (size_t i = 0; i < tracks.size(); ++i) {
        if (assignment[i] >= 0) {
            const qsizetype detectionIndex = candidates[static_cast<size_t>(assignment[i])];
            used[static_cast<size_t>(detectionIndex)] = true;
            _applyDetection(*tracks[i], detections[detectionIndex], timeMs);
        }
    }
}

void ObjectTracker::_discardDuplicates()
{
    // E.g. a truck that turns out to be the known bus, which was not recognized for a moment
    for (Track& track : _tracks) {
        const bool duplicate =
            track.id == 0 && std::any_of(_tracks.cbegin(), _tracks.cend(), [&track](const Track& other) {
                return other.id > 0 && other.matched &&
                       NonMaxSuppression::intersectionOverUnion(other.rect, track.rect) >= kSameObjectOverlap;
            });
        if (duplicate) {
            track.matched = false;
        }
    }
}

void ObjectTracker::_confirmTracks(qint64 timeMs)
{
    for (Track& track : _tracks) {
        const bool seenLongEnough = track.hitCount >= 2 && timeMs - track.firstSeen >= _parameters.confirmationTimeMs;
        if (track.id == 0 && (track.hitCount >= _parameters.confirmationHits || seenLongEnough)) {
            track.id = ++_lastId;
        }
    }
}

void ObjectTracker::_addNewTracks(const QList<Detection>& detections, std::vector<bool>& used, qint64 timeMs)
{
    for (qsizetype i = 0; i < detections.size(); ++i) {
        const Detection& detection = detections[i];
        if (used[static_cast<size_t>(i)] || detection.confidence < _parameters.highConfidence) {
            continue;
        }
        bool duplicate = false;
        for (qsizetype other = 0; other < detections.size() && !duplicate; ++other) {
            duplicate =
                used[static_cast<size_t>(other)] &&
                NonMaxSuppression::intersectionOverUnion(detections[other].rect, detection.rect) >= kSameObjectOverlap;
        }
        if (duplicate) {
            continue;
        }
        used[static_cast<size_t>(i)] = true;
        Track track{.motion = BoxMotionFilter(detection.rect), .firstSeen = timeMs, .confidence = detection.confidence};
        _applyDetection(track, detection, timeMs);
        _tracks.push_back(std::move(track));
    }
}

void ObjectTracker::_applyDetection(Track& track, const Detection& detection, qint64 timeMs)
{
    track.motion.correct(detection.rect);
    track.rect = detection.rect;
    track.lastSeenRect = detection.rect;
    track.lastSeen = timeMs;
    track.matched = true;
    track.confidence += _parameters.confidenceSmoothing * (detection.confidence - track.confidence);

    for (auto& [classId, score] : track.classScores) {
        score *= kClassScoreDecay;
    }
    const float detectedScore = track.classScores[detection.classId] += detection.confidence;
    if (track.classId < 0 || detectedScore > track.classScores[track.classId]) {
        track.classId = detection.classId;
    }

    ++track.hitCount;
}
