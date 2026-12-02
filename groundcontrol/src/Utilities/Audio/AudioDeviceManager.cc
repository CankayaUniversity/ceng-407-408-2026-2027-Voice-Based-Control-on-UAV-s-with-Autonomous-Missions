#include "AudioDeviceManager.h"

#include <QtCore/QTimer>

#include "Fact.h"
#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(AudioDeviceManagerLog, "Utilities.AudioDeviceManager")

Q_APPLICATION_STATIC(AudioDeviceManager, _audioDeviceManager);

AudioDeviceManager::AudioDeviceManager(QObject* parent) : QObject(parent), _mediaDevices(new QMediaDevices(this))
{
    (void) connect(_mediaDevices, &QMediaDevices::audioInputsChanged, this,
                   &AudioDeviceManager::_updateAvailableDevices);
    _updateAvailableDevices();
    if (_audioInputDevices.isEmpty()) {
        _scheduleDeferredRefreshIfEmpty();
    }
}

AudioDeviceManager::~AudioDeviceManager() {}

AudioDeviceManager* AudioDeviceManager::instance()
{
    return _audioDeviceManager();
}

void AudioDeviceManager::init(Fact* selectedMicrophoneFact)
{
    if (_selectedMicrophoneFact) {
        (void) disconnect(_selectedMicrophoneFact, &Fact::rawValueChanged, this,
                          &AudioDeviceManager::_onFactValueChanged);
    }

    _selectedMicrophoneFact = selectedMicrophoneFact;

    QString requestedName = _selectedMicrophoneName;
    if (_selectedMicrophoneFact) {
        (void) connect(_selectedMicrophoneFact, &Fact::rawValueChanged, this, &AudioDeviceManager::_onFactValueChanged);
        requestedName = _selectedMicrophoneFact->rawValue().toString().trimmed();
    }

    _audioInputDevices = QMediaDevices::audioInputs();
    qCDebug(AudioDeviceManagerLog) << "Available microphones updated, count:" << _audioInputDevices.count();
    emit availableMicrophonesChanged();

    _updateSelectedDevice(requestedName, true, true, QMediaDevices::defaultAudioInput());

    if (_audioInputDevices.isEmpty()) {
        _scheduleDeferredRefreshIfEmpty();
    }
}

QStringList AudioDeviceManager::availableMicrophones() const
{
    QStringList names;
    for (const QAudioDevice& device : _audioInputDevices) {
        names.append(device.description());
    }
    return names;
}

QString AudioDeviceManager::selectedMicrophone() const
{
    return _selectedMicrophoneName;
}

void AudioDeviceManager::setSelectedMicrophone(const QString& microphone)
{
    const QString trimmed = microphone.trimmed();
    if (_selectedMicrophoneName == trimmed) {
        if (_selectedMicrophoneFact && _selectedMicrophoneFact->rawValue().toString() != _selectedMicrophoneName) {
            _selectedMicrophoneFact->setRawValue(_selectedMicrophoneName);
        }
        return;
    }

    _updateSelectedDevice(trimmed, trimmed.isEmpty(), true, QMediaDevices::defaultAudioInput());
}

int AudioDeviceManager::selectedMicrophoneIndex() const
{
    if (_selectedMicrophoneName.isEmpty()) {
        return -1;
    }
    return availableMicrophones().indexOf(_selectedMicrophoneName);
}

void AudioDeviceManager::setSelectedMicrophoneIndex(int index)
{
    const QStringList names = availableMicrophones();
    if (index >= 0 && index < names.count()) {
        setSelectedMicrophone(names.at(index));
    }
}

bool AudioDeviceManager::isMicrophoneActive() const
{
    return _isMicrophoneActive;
}

int AudioDeviceManager::sampleRate() const
{
    return _isMicrophoneActive ? _selectedDevice.preferredFormat().sampleRate() : 0;
}

int AudioDeviceManager::channelCount() const
{
    return _isMicrophoneActive ? _selectedDevice.preferredFormat().channelCount() : 0;
}

QString AudioDeviceManager::sampleFormat() const
{
    return _isMicrophoneActive ? _sampleFormatToString(_selectedDevice.preferredFormat().sampleFormat()) : QString();
}

QString AudioDeviceManager::deviceId() const
{
    return _isMicrophoneActive ? QString::fromUtf8(_selectedDevice.id()) : QString();
}

bool AudioDeviceManager::isDefaultDevice() const
{
    return _isMicrophoneActive && _selectedDevice.isDefault();
}

QAudioDevice AudioDeviceManager::selectedAudioDevice() const
{
    return _isMicrophoneActive ? _selectedDevice : QAudioDevice();
}

QAudioFormat AudioDeviceManager::preferredAudioFormat() const
{
    return _isMicrophoneActive ? _selectedDevice.preferredFormat() : QAudioFormat();
}

void AudioDeviceManager::_updateAvailableDevices()
{
    _applyAvailableDevices(QMediaDevices::audioInputs(), QMediaDevices::defaultAudioInput());
}

void AudioDeviceManager::_applyAvailableDevices(const QList<QAudioDevice>& devices, const QAudioDevice& defaultDevice)
{
    _audioInputDevices = devices;
    qCDebug(AudioDeviceManagerLog) << "Available microphones updated, count:" << _audioInputDevices.count();

    emit availableMicrophonesChanged();
    _updateSelectedDevice(_selectedMicrophoneName, true, true, defaultDevice);
}

void AudioDeviceManager::_onFactValueChanged()
{
    if (!_selectedMicrophoneFact) {
        return;
    }

    const QString factName = _selectedMicrophoneFact->rawValue().toString().trimmed();
    if (_selectedMicrophoneName != factName) {
        _updateSelectedDevice(factName, factName.isEmpty(), true, QMediaDevices::defaultAudioInput());
    }
}

QAudioDevice AudioDeviceManager::_resolveDefaultDevice(const QAudioDevice& defaultDevice) const
{
    if (_audioInputDevices.isEmpty()) {
        return QAudioDevice();
    }

    if (!defaultDevice.isNull()) {
        for (const QAudioDevice& device : _audioInputDevices) {
            if (device.id() == defaultDevice.id()) {
                return device;
            }
        }
    }

    for (const QAudioDevice& device : _audioInputDevices) {
        if (device.isDefault()) {
            return device;
        }
    }

    if (!defaultDevice.isNull()) {
        for (const QAudioDevice& device : _audioInputDevices) {
            if (device.description() == defaultDevice.description()) {
                return device;
            }
        }
    }

    return _audioInputDevices.first();
}

void AudioDeviceManager::_updateSelectedDevice(const QString& requestedName, bool allowFallbackToDefault,
                                               bool forceIndexSignal, const QAudioDevice& defaultDevice)
{
    const QString prevName = _selectedMicrophoneName;
    const int prevIndex = selectedMicrophoneIndex();
    const bool prevActive = _isMicrophoneActive;

    QString resolvedName = requestedName.trimmed();
    QAudioDevice matchedDevice;

    if (!resolvedName.isEmpty()) {
        for (const QAudioDevice& device : _audioInputDevices) {
            if (device.description() == resolvedName) {
                matchedDevice = device;
                break;
            }
        }
    }

    if (matchedDevice.isNull() && !_audioInputDevices.isEmpty() && (resolvedName.isEmpty() || allowFallbackToDefault)) {
        matchedDevice = _resolveDefaultDevice(defaultDevice);
        resolvedName = matchedDevice.description();
    }

    _selectedMicrophoneName = resolvedName;
    _selectedDevice = matchedDevice;
    _isMicrophoneActive = !_selectedDevice.isNull();

    if (_selectedMicrophoneFact && _selectedMicrophoneFact->rawValue().toString() != _selectedMicrophoneName) {
        if (_isMicrophoneActive || !allowFallbackToDefault) {
            _selectedMicrophoneFact->setRawValue(_selectedMicrophoneName);
        }
    }

    const int newIndex = selectedMicrophoneIndex();
    const bool nameChanged = (prevName != _selectedMicrophoneName);
    const bool activeChanged = (prevActive != _isMicrophoneActive);

    qCDebug(AudioDeviceManagerLog) << "Selected device:" << _selectedMicrophoneName << "index:" << newIndex
                                   << "active:" << _isMicrophoneActive;

    if (nameChanged) {
        emit selectedMicrophoneChanged(_selectedMicrophoneName);
    }
    if (forceIndexSignal || nameChanged || prevIndex != newIndex) {
        emit selectedMicrophoneIndexChanged(newIndex);
    }
    if (activeChanged) {
        emit isMicrophoneActiveChanged(_isMicrophoneActive);
    }
    emit specsChanged();
}

void AudioDeviceManager::_scheduleDeferredRefreshIfEmpty()
{
    if (_deferredRefreshScheduled) {
        return;
    }

    _deferredRefreshScheduled = true;
    QTimer::singleShot(0, this, [this]() {
        if (_audioInputDevices.isEmpty()) {
            _updateAvailableDevices();
        }
    });
}

QString AudioDeviceManager::_sampleFormatToString(QAudioFormat::SampleFormat format)
{
    switch (format) {
        case QAudioFormat::UInt8:
            return QStringLiteral("UInt8");
        case QAudioFormat::Int16:
            return QStringLiteral("Int16");
        case QAudioFormat::Int32:
            return QStringLiteral("Int32");
        case QAudioFormat::Float:
            return QStringLiteral("Float32");
        case QAudioFormat::Unknown:
        default:
            return QStringLiteral("Unknown");
    }
}