#include "ConfirmationQueue.h"

#include <algorithm>

ConfirmationQueue::ConfirmationQueue(QObject* parent) : QObject(parent) {}

void ConfirmationQueue::setPending(const QList<MissionIntent>& intents, const QString& transcript, bool groupSteps)
{
    _groupSteps = groupSteps;
    _intents = intents;
    _enabled = QList<bool>(_intents.size(), true);
    _transcript = transcript;
    emit changed();
}

void ConfirmationQueue::toggle(int index)
{
    if (index < 0 || index >= _enabled.size()) {
        return;
    }

    // Never leave an automatically inserted arm or takeoff selected without its goal.
    if (_groupSteps) {
        _enabled.fill(!_enabled.at(index));
    } else {
        _enabled[index] = !_enabled[index];
    }
    emit changed();
}

void ConfirmationQueue::clear()
{
    if (_intents.isEmpty() && _enabled.isEmpty() && _transcript.isEmpty()) {
        return;
    }

    _intents.clear();
    _enabled.clear();
    _transcript.clear();
    emit changed();
}

QVariantList ConfirmationQueue::intentsVariant() const
{
    QVariantList list;
    list.reserve(_intents.size());
    for (const MissionIntent& intent : _intents) {
        list.append(QVariant::fromValue(intent));
    }
    return list;
}

QVariantList ConfirmationQueue::enabledVariant() const
{
    QVariantList list;
    list.reserve(_enabled.size());
    for (bool enabled : _enabled) {
        list.append(enabled);
    }
    return list;
}

int ConfirmationQueue::activeCount() const
{
    return static_cast<int>(std::count(_enabled.cbegin(), _enabled.cend(), true));
}

QList<MissionIntent> ConfirmationQueue::approvedIntents() const
{
    QList<MissionIntent> approved;
    approved.reserve(_intents.size());
    for (qsizetype i = 0; i < _intents.size(); ++i) {
        if (_enabled.value(i, true)) {
            approved.append(_intents.at(i));
        }
    }
    return approved;
}
