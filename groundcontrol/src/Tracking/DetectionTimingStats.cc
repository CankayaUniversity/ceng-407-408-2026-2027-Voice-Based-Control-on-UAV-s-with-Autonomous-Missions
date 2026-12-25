#include "DetectionTimingStats.h"

#include <algorithm>

void DetectionTimingStats::add(qint64 preprocess, qint64 inference, qint64 postprocess)
{
    _preprocess.add(preprocess);
    _inference.add(inference);
    _postprocess.add(postprocess);
    ++_frameCount;
}

QString DetectionTimingStats::summary() const
{
    return QStringLiteral("%1 frames, preprocess %2, inference %3, postprocess %4")
        .arg(_frameCount)
        .arg(_preprocess.summary(_frameCount), _inference.summary(_frameCount), _postprocess.summary(_frameCount));
}

void DetectionTimingStats::Stage::add(qint64 duration)
{
    total += duration;
    maximum = std::max(maximum, duration);
}

QString DetectionTimingStats::Stage::summary(int frameCount) const
{
    constexpr double kNanosecondsPerMillisecond = 1e6;
    const double average = (frameCount > 0) ? static_cast<double>(total) / frameCount : 0.0;
    return QStringLiteral("avg %1 max %2 ms")
        .arg(average / kNanosecondsPerMillisecond, 0, 'f', 1)
        .arg(static_cast<double>(maximum) / kNanosecondsPerMillisecond, 0, 'f', 1);
}
