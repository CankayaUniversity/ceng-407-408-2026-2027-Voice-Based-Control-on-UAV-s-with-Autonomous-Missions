#include "ObjectSelection.h"

#include <algorithm>

ObjectSelection::ObjectSelection(QObject* parent) : QObject(parent) {}

ObjectSelection::State ObjectSelection::state() const
{
    if (_selected.id == 0) {
        return State::None;
    }
    return _selected.lost ? State::Lost : State::Visible;
}

void ObjectSelection::toggle(int objectId)
{
    const bool known = std::any_of(_objects.cbegin(), _objects.cend(),
                                   [objectId](const TrackedObject& object) { return object.id == objectId; });
    if (known) {
        _select(objectId == _selected.id ? 0 : objectId);
    }
}

void ObjectSelection::clear()
{
    _select(0);
}

void ObjectSelection::setObjects(const QList<TrackedObject>& objects, const QStringList& labels)
{
    _objects = objects;
    _labels = labels;
    _select(_selected.id);
}

void ObjectSelection::_select(int objectId)
{
    const bool hadSelection = _selected.id != 0;
    const auto object = std::find_if(_objects.cbegin(), _objects.cend(),
                                     [objectId](const TrackedObject& candidate) { return candidate.id == objectId; });
    _selected = (object != _objects.cend()) ? *object : TrackedObject();
    if (hadSelection || _selected.id != 0) {
        emit changed();
    }
}
