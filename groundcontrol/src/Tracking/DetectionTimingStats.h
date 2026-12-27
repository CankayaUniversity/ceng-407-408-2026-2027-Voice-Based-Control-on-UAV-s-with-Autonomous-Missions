#pragma once

#include <QtCore/QString>
#include <QtCore/QtTypes>

/// \brief Accumulates per-stage detection times, so that they can be logged as one periodic summary.
class DetectionTimingStats
{
public:
    /// Durations in nanoseconds.
    void add(qint64 preprocess, qint64 inference, qint64 postprocess);

    void reset() { *this = DetectionTimingStats(); }

    int frameCount() const { return _frameCount; }

    /// Average and maximum of every stage in milliseconds.
    QString summary() const;

private:
    struct Stage
    {
        void add(qint64 duration);
        QString summary(int frameCount) const;

        qint64 total = 0;
        qint64 maximum = 0;
    };

    Stage _preprocess;
    Stage _inference;
    Stage _postprocess;
    int _frameCount = 0;
};
