#include "ConfirmationQueue.h"

#include <algorithm>

ConfirmationQueue::ConfirmationQueue(QObject* parent) : QObject(parent) {}

void ConfirmationQueue::setPending(const QList<MissionIntent>& intents, const QString& transcript)
{
    _intents = intents;
    _enabled = QList<bool>(_intents.size(), true);
    _transcript = transcript;
    _updatePrerequisites();
    emit changed();
}

void ConfirmationQueue::toggle(int index)
{
    if (index < 0 || index >= _enabled.size() || _intents.at(index).generatedPrerequisite) {
        return;
    }

    _enabled[index] = !_enabled.at(index);
    _updatePrerequisites();
    emit changed();
}

void ConfirmationQueue::_updatePrerequisites()
{
    for (qsizetype i = 0; i < _intents.size(); ++i) {
        if (_intents.at(i).generatedPrerequisite) {
            _enabled[i] = false;
        }
    }

    // Dependencies point backwards. One reverse pass covers goal -> takeoff -> arm.
    for (qsizetype i = _intents.size(); i-- > 0;) {
        const auto required = _intents.at(i).prerequisiteIndex;
        if (_enabled.at(i) && required >= 0 && required < i && _intents.at(required).generatedPrerequisite) {
            _enabled[required] = true;
        }
    }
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
    const MissionIntent* previous = nullptr;
    for (qsizetype i = 0; i < _intents.size(); ++i) {
        const auto& intent = _intents.at(i);
        auto row = intent;
        // A bare orbit uses the position at dispatch, not a fixed mission coordinate.
        if (intent.action == VoiceCommandAction::Orbit &&
            !intent.parameters.contains(VoiceCommandParam::waypointNumber()) && previous &&
            previous->action == VoiceCommandAction::GotoWaypoint &&
            previous->targetVehicleId == intent.targetVehicleId) {
            row.displaySummary =
                tr("Orbit around arrival position at waypoint %1 (radius %2 m)")
                    .arg(previous->parameters.value(VoiceCommandParam::waypointNumber()).toInt())
                    .arg(intent.parameters.value(VoiceCommandParam::distance(), VoiceCommandParam::defaultOrbitRadiusM)
                             .toDouble());
        }
        list.append(QVariant::fromValue(row));
        if (_enabled.at(i)) {
            previous = &intent;
        }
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
