#include "AudioDeviceManagerTest.h"

#include <QtMultimedia/QMediaDevices>
#include <QtTest/QSignalSpy>

#include "AudioDeviceManager.h"
#include "Fact.h"
#include "VoiceCommandManager.h"

void AudioDeviceManagerTest::init()
{
    UnitTest::init();
    ignoreLogMessage("qt.multimedia.pipewire.registry", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Failed to connect to pipewire")));
    ignoreLogMessage("default", QtWarningMsg, QRegularExpression(QStringLiteral("PulseAudioService|secure directory")));
}

void AudioDeviceManagerTest::cleanup()
{
    AudioDeviceManager::instance()->init(nullptr);
    UnitTest::cleanup();
}

void AudioDeviceManagerTest::_testInitialState()
{
    AudioDeviceManager* manager = AudioDeviceManager::instance();
    QVERIFY(manager != nullptr);

    const QStringList mics = manager->availableMicrophones();
    QCOMPARE(mics.count(), manager->availableMicrophones().count());
}

void AudioDeviceManagerTest::_testAvailableMicrophones()
{
    AudioDeviceManager* manager = AudioDeviceManager::instance();
    const QStringList mics = manager->availableMicrophones();
    for (const QString& mic : mics) {
        QVERIFY(!mic.isEmpty());
    }
}

void AudioDeviceManagerTest::_testSelectionAndPersistence()
{
    AudioDeviceManager* manager = AudioDeviceManager::instance();
    Fact fact(0, QStringLiteral("selectedMicrophone"), FactMetaData::valueTypeString, this);
    fact.setRawValue(QString());

    manager->init(&fact);

    const QStringList mics = manager->availableMicrophones();
    if (!mics.isEmpty()) {
        const QString targetMic = mics.first();
        manager->setSelectedMicrophone(targetMic);

        QCOMPARE(manager->selectedMicrophone(), targetMic);
        QCOMPARE(fact.rawValue().toString(), targetMic);
        QCOMPARE(manager->selectedMicrophoneIndex(), 0);
        QVERIFY(manager->isMicrophoneActive());
        QVERIFY(!manager->selectedAudioDevice().isNull());
        QCOMPARE(manager->selectedAudioDevice().description(), targetMic);

        manager->setSelectedMicrophoneIndex(0);
        QCOMPARE(manager->selectedMicrophone(), targetMic);
    }
}

void AudioDeviceManagerTest::_testInvalidDeviceState()
{
    AudioDeviceManager* manager = AudioDeviceManager::instance();
    Fact fact(0, QStringLiteral("selectedMicrophone"), FactMetaData::valueTypeString, this);

    const QString invalidMicName = QStringLiteral("__NonExistent_Microphone_XYZ__");
    fact.setRawValue(invalidMicName);
    manager->init(&fact);

    // Setting an invalid microphone must be maintained internally without crash
    manager->setSelectedMicrophone(invalidMicName);
    QCOMPARE(manager->selectedMicrophone(), invalidMicName);
    QCOMPARE(fact.rawValue().toString(), invalidMicName);

    // Invalid state should be reflected internally:
    QVERIFY(!manager->isMicrophoneActive());
    QVERIFY(manager->selectedAudioDevice().isNull());
    QCOMPARE(manager->selectedMicrophoneIndex(), -1);
    QCOMPARE(manager->sampleRate(), 0);
    QCOMPARE(manager->channelCount(), 0);
    QVERIFY(manager->sampleFormat().isEmpty());
    QVERIFY(manager->deviceId().isEmpty());
    QVERIFY(!manager->isDefaultDevice());
}

void AudioDeviceManagerTest::_testSignalEmissions()
{
    AudioDeviceManager* manager = AudioDeviceManager::instance();
    QSignalSpy spySelectedMic(manager, &AudioDeviceManager::selectedMicrophoneChanged);
    QSignalSpy spySelectedIndex(manager, &AudioDeviceManager::selectedMicrophoneIndexChanged);
    QSignalSpy spyActive(manager, &AudioDeviceManager::isMicrophoneActiveChanged);
    QSignalSpy spySpecs(manager, &AudioDeviceManager::specsChanged);

    const QString dummyName1 = QStringLiteral("__Dummy_Mic_1__");
    manager->setSelectedMicrophone(dummyName1);

    QVERIFY(spySelectedMic.count() >= 1);
    QVERIFY(spySelectedIndex.count() >= 1);
    QVERIFY(spySpecs.count() >= 1);

    const QString dummyName2 = QStringLiteral("__Dummy_Mic_2__");
    manager->setSelectedMicrophone(dummyName2);

    QVERIFY(spySelectedMic.count() >= 2);
    QVERIFY(spySelectedIndex.count() >= 2);
}

void AudioDeviceManagerTest::_testSpecs()
{
    AudioDeviceManager* manager = AudioDeviceManager::instance();
    const QStringList mics = manager->availableMicrophones();

    if (!mics.isEmpty()) {
        manager->setSelectedMicrophone(mics.first());
        if (manager->isMicrophoneActive()) {
            QVERIFY(manager->sampleRate() > 0);
            QVERIFY(manager->channelCount() > 0);
            QVERIFY(!manager->sampleFormat().isEmpty());
            QVERIFY(!manager->deviceId().isEmpty());
        }
    }
}

void AudioDeviceManagerTest::_testDefaultSelectionOnFreshInit()
{
    AudioDeviceManager localManager;
    Fact fact(0, QStringLiteral("selectedMicrophone"), FactMetaData::valueTypeString, this);
    fact.setRawValue(QString());

    localManager.init(&fact);

    if (!localManager.availableMicrophones().isEmpty()) {
        const QString expectedMic =
            localManager._resolveDefaultDevice(QMediaDevices::defaultAudioInput()).description();
        QVERIFY(!expectedMic.isEmpty());
        QCOMPARE(localManager.selectedMicrophone(), expectedMic);
        QCOMPARE(fact.rawValue().toString(), expectedMic);
        QVERIFY(localManager.selectedMicrophoneIndex() >= 0);
        QVERIFY(localManager.isMicrophoneActive());
        QVERIFY(!localManager.selectedAudioDevice().isNull());
    } else {
        QVERIFY(!localManager.isMicrophoneActive());
        QCOMPARE(localManager.selectedMicrophoneIndex(), -1);
    }
}

void AudioDeviceManagerTest::_testStaleFactFallbackToDefault()
{
    AudioDeviceManager localManager;
    Fact fact(0, QStringLiteral("selectedMicrophone"), FactMetaData::valueTypeString, this);

    localManager._selectedMicrophoneName.clear();
    localManager._applyAvailableDevices({}, QAudioDevice());

    const QString staleMic = QStringLiteral("__Stale_Disconnected_Mic__");
    fact.setRawValue(staleMic);

    QSignalSpy spyMic(&localManager, &AudioDeviceManager::selectedMicrophoneChanged);
    QSignalSpy spyIndex(&localManager, &AudioDeviceManager::selectedMicrophoneIndexChanged);
    QSignalSpy spyActive(&localManager, &AudioDeviceManager::isMicrophoneActiveChanged);

    localManager.init(&fact);

    if (!localManager.availableMicrophones().isEmpty()) {
        const QString expectedMic =
            localManager._resolveDefaultDevice(QMediaDevices::defaultAudioInput()).description();
        QCOMPARE(localManager.selectedMicrophone(), expectedMic);
        QVERIFY(localManager.selectedMicrophone() != staleMic);
        QCOMPARE(fact.rawValue().toString(), expectedMic);
        QVERIFY(localManager.isMicrophoneActive());
        QVERIFY(localManager.selectedMicrophoneIndex() >= 0);
        QVERIFY(spyMic.count() >= 1);
        QVERIFY(spyIndex.count() >= 1);
        QCOMPARE(spyActive.count(), 1);
        QCOMPARE(spyActive.first().first().toBool(), true);
    } else {
        QCOMPARE(localManager.selectedMicrophone(), staleMic);
        QVERIFY(!localManager.isMicrophoneActive());
    }
}

void AudioDeviceManagerTest::_testAsyncDeviceArrivalActivatesVoiceCommand()
{
    AudioDeviceManager localManager;
    Fact fact(0, QStringLiteral("selectedMicrophone"), FactMetaData::valueTypeString, this);
    fact.setRawValue(QString());

    VoiceCommandManager voiceManager(nullptr, &localManager, nullptr, this);
    localManager.init(&fact);

    localManager._applyAvailableDevices({}, QAudioDevice());
    localManager._selectedMicrophoneName.clear();
    fact.setRawValue(QString());

    QVERIFY(!localManager.isMicrophoneActive());
    QCOMPARE(localManager.selectedMicrophoneIndex(), -1);
    QVERIFY(!voiceManager.isMicrophoneActive());

    bool activeWhenNameChanged = false;
    (void) connect(&localManager, &AudioDeviceManager::selectedMicrophoneChanged, this,
                   [&localManager, &activeWhenNameChanged](const QString&) {
                       activeWhenNameChanged = localManager.isMicrophoneActive();
                   });

    QSignalSpy spyAvailable(&localManager, &AudioDeviceManager::availableMicrophonesChanged);
    QSignalSpy spySelectedMic(&localManager, &AudioDeviceManager::selectedMicrophoneChanged);
    QSignalSpy spySelectedIndex(&localManager, &AudioDeviceManager::selectedMicrophoneIndexChanged);
    QSignalSpy spyDeviceActive(&localManager, &AudioDeviceManager::isMicrophoneActiveChanged);
    QSignalSpy spyVoiceActive(&voiceManager, &VoiceCommandManager::microphoneActiveChanged);

    const QList<QAudioDevice> hostInputs = QMediaDevices::audioInputs();
    localManager._applyAvailableDevices(hostInputs, QMediaDevices::defaultAudioInput());

    if (!hostInputs.isEmpty()) {
        QVERIFY(localManager.isMicrophoneActive());
        QVERIFY(voiceManager.isMicrophoneActive());
        QVERIFY(localManager.selectedMicrophoneIndex() >= 0);
        QCOMPARE(fact.rawValue().toString(), localManager.selectedMicrophone());
        QVERIFY(activeWhenNameChanged);
        QCOMPARE(spyAvailable.count(), 1);
        QCOMPARE(spySelectedMic.count(), 1);
        QCOMPARE(spySelectedIndex.count(), 1);
        QCOMPARE(spyDeviceActive.count(), 1);
        QCOMPARE(spyDeviceActive.first().first().toBool(), true);
        QCOMPARE(spyVoiceActive.count(), 1);
        QCOMPARE(spyVoiceActive.first().first().toBool(), true);
    }
}

void AudioDeviceManagerTest::_testFactClearedReselectsDefault()
{
    AudioDeviceManager localManager;
    Fact fact(0, QStringLiteral("selectedMicrophone"), FactMetaData::valueTypeString, this);
    localManager.init(&fact);

    if (!localManager.availableMicrophones().isEmpty()) {
        localManager.setSelectedMicrophone(QStringLiteral("__Temporary_Invalid_Mic__"));
        QVERIFY(!localManager.isMicrophoneActive());

        QSignalSpy spyActive(&localManager, &AudioDeviceManager::isMicrophoneActiveChanged);
        QSignalSpy spyIndex(&localManager, &AudioDeviceManager::selectedMicrophoneIndexChanged);

        fact.setRawValue(QString());

        const QString expectedMic =
            localManager._resolveDefaultDevice(QMediaDevices::defaultAudioInput()).description();
        QVERIFY(localManager.isMicrophoneActive());
        QCOMPARE(localManager.selectedMicrophone(), expectedMic);
        QCOMPARE(fact.rawValue().toString(), localManager.selectedMicrophone());
        QVERIFY(localManager.selectedMicrophoneIndex() >= 0);
        QCOMPARE(spyActive.count(), 1);
        QVERIFY(spyIndex.count() >= 1);
    }
}

UT_REGISTER_TEST(AudioDeviceManagerTest, TestLabel::Unit, TestLabel::Utilities)
