#pragma once

#include <QtCore/QMutex>
#include <QtMultimedia/QVideoFrame>

/// \brief Thread-safe single-frame slot between the video and detection threads.
///
/// A new frame replaces an unread one, so a slow consumer always gets the latest frame and no queue can build up.
class LatestFrameMailbox
{
    Q_DISABLE_COPY_MOVE(LatestFrameMailbox)

public:
    LatestFrameMailbox() = default;

    /// Stores the frame, dropping any unread one. Invalid frames are ignored.
    /// Returns true if the slot was empty, meaning the consumer must be notified. On false the notification for the
    /// frame that was already waiting covers this one too, so wake-ups never pile up behind a slow consumer.
    bool put(const QVideoFrame& frame);

    /// Removes and returns the stored frame, or an invalid frame if the slot is empty.
    QVideoFrame take();

    /// Discards the stored frame, releasing its video memory.
    void clear() { (void) take(); }

    /// Number of frames replaced before being read.
    quint64 droppedCount() const;

private:
    mutable QMutex _mutex;
    QVideoFrame _frame;
    quint64 _droppedCount = 0;
};
