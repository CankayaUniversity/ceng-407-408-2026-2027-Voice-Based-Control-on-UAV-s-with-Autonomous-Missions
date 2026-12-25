#include "LatestFrameMailbox.h"

#include <QtCore/QMutexLocker>

// Frames are swapped under the lock but destroyed after it: releasing one may return a buffer to the video decoder.

bool LatestFrameMailbox::put(const QVideoFrame& frame)
{
    if (!frame.isValid()) {
        return false;
    }

    QVideoFrame previous(frame);
    const QMutexLocker locker(&_mutex);
    _frame.swap(previous);
    const bool wasEmpty = !previous.isValid();
    if (!wasEmpty) {
        ++_droppedCount;
    }
    return wasEmpty;
}

QVideoFrame LatestFrameMailbox::take()
{
    QVideoFrame frame;
    const QMutexLocker locker(&_mutex);
    _frame.swap(frame);
    return frame;
}

quint64 LatestFrameMailbox::droppedCount() const
{
    const QMutexLocker locker(&_mutex);
    return _droppedCount;
}
