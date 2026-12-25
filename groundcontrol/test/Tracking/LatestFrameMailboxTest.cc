#include "LatestFrameMailboxTest.h"

#include <QtCore/QThread>
#include <QtTest/QTest>
#include <atomic>

#include "LatestFrameMailbox.h"
#include "TestVideoFrame.h"

namespace {

constexpr int kConcurrentFrameCount = 20000;

/// Counts living buffers to prove that dropped frames are released.
class CountedVideoBuffer : public TestVideoBuffer
{
public:
    explicit CountedVideoBuffer(std::atomic<int>& liveCount)
        : TestVideoBuffer(QVideoFrameFormat(QSize(2, 2), QVideoFrameFormat::Format_Y8)), _liveCount(liveCount)
    {
        ++_liveCount;
    }

    ~CountedVideoBuffer() override { --_liveCount; }

private:
    std::atomic<int>& _liveCount;
};

/// The start time doubles as the frame number.
QVideoFrame numberedFrame(std::atomic<int>& liveCount, qint64 number)
{
    QVideoFrame frame(std::make_unique<CountedVideoBuffer>(liveCount));
    frame.setStartTime(number);
    return frame;
}

}  // namespace

void LatestFrameMailboxTest::_testLatestFrameWins()
{
    std::atomic<int> liveCount = 0;
    LatestFrameMailbox mailbox;
    for (int i = 1; i <= 5; ++i) {
        (void) mailbox.put(numberedFrame(liveCount, i));
    }

    QCOMPARE(mailbox.take().startTime(), 5);
    QCOMPARE(mailbox.droppedCount(), 4);
    QVERIFY(!mailbox.take().isValid());
}

void LatestFrameMailboxTest::_testNotifiesOnlyWhenEmpty()
{
    std::atomic<int> liveCount = 0;
    LatestFrameMailbox mailbox;
    QVERIFY(mailbox.put(numberedFrame(liveCount, 1)));
    QVERIFY(!mailbox.put(numberedFrame(liveCount, 2)));
    QVERIFY(mailbox.take().isValid());
    QVERIFY(mailbox.put(numberedFrame(liveCount, 3)));
    mailbox.clear();
    QVERIFY(mailbox.put(numberedFrame(liveCount, 4)));
}

void LatestFrameMailboxTest::_testInvalidFrameIsIgnored()
{
    std::atomic<int> liveCount = 0;
    LatestFrameMailbox mailbox;
    QVERIFY(!mailbox.put(QVideoFrame()));
    QVERIFY(!mailbox.take().isValid());

    (void) mailbox.put(numberedFrame(liveCount, 1));
    QVERIFY(!mailbox.put(QVideoFrame()));
    QCOMPARE(mailbox.take().startTime(), 1);
    QCOMPARE(mailbox.droppedCount(), 0);
}

void LatestFrameMailboxTest::_testReleasesReplacedAndClearedFrames()
{
    std::atomic<int> liveCount = 0;
    LatestFrameMailbox mailbox;
    for (int i = 0; i < 10; ++i) {
        (void) mailbox.put(numberedFrame(liveCount, i));
        QCOMPARE(liveCount.load(), 1);
    }
    mailbox.clear();
    QCOMPARE(liveCount.load(), 0);
}

void LatestFrameMailboxTest::_testConcurrentPutAndTake()
{
    std::atomic<int> liveCount = 0;
    LatestFrameMailbox mailbox;
    std::atomic<bool> producerDone = false;

    const std::unique_ptr<QThread> producer(QThread::create([&]() {
        for (int i = 1; i <= kConcurrentFrameCount; ++i) {
            (void) mailbox.put(numberedFrame(liveCount, i));
        }
        producerDone = true;
    }));
    producer->start();

    // Read on this thread without waiting, to provoke as many collisions as possible.
    quint64 takenCount = 0;
    qint64 lastNumber = 0;
    bool ordered = true;
    while (true) {
        const bool finalPass = producerDone;
        const QVideoFrame frame = mailbox.take();
        if (frame.isValid()) {
            ordered = ordered && frame.startTime() > lastNumber;
            lastNumber = frame.startTime();
            ++takenCount;
        } else if (finalPass) {
            break;
        }
    }
    QVERIFY(producer->wait(TestTimeout::longMs()));

    QVERIFY2(ordered, "A frame was delivered twice or out of order");
    QCOMPARE(lastNumber, kConcurrentFrameCount);
    QCOMPARE(takenCount + mailbox.droppedCount(), quint64{kConcurrentFrameCount});
    QCOMPARE(liveCount.load(), 0);
}

void LatestFrameMailboxTest::_testConcurrentWakeUps()
{
    // Same hand-off as the live pipeline: the producer posts an event only when put() asks for it.
    std::atomic<int> liveCount = 0;
    LatestFrameMailbox mailbox;
    std::atomic<quint64> takenCount = 0;
    std::atomic<quint64> emptyWakeUps = 0;
    std::atomic<qint64> lastNumber = 0;

    QThread consumerThread;
    QObject consumer;
    consumer.moveToThread(&consumerThread);
    consumerThread.start();
    const auto stopThread = qScopeGuard([&consumerThread]() {
        consumerThread.quit();
        consumerThread.wait();
    });

    const auto onWakeUp = [&]() {
        const QVideoFrame frame = mailbox.take();
        if (!frame.isValid()) {
            ++emptyWakeUps;
            return;
        }
        ++takenCount;
        lastNumber = frame.startTime();
    };
    for (int i = 1; i <= kConcurrentFrameCount; ++i) {
        if (mailbox.put(numberedFrame(liveCount, i))) {
            QVERIFY(QMetaObject::invokeMethod(&consumer, onWakeUp, Qt::QueuedConnection));
        }
    }

    // The last frame must arrive without any further put(), otherwise a wake-up was lost.
    QTRY_COMPARE_WITH_TIMEOUT(lastNumber.load(), qint64{kConcurrentFrameCount}, TestTimeout::longMs());
    QCOMPARE(emptyWakeUps.load(), quint64{0});
    QCOMPARE(takenCount + mailbox.droppedCount(), quint64{kConcurrentFrameCount});
}

UT_REGISTER_TEST_LIGHTWEIGHT(LatestFrameMailboxTest, TestLabel::Unit, TestLabel::Utilities)
