#include "DetectionListModel.h"

#include <algorithm>

DetectionListModel::DetectionListModel(QObject* parent) : QAbstractListModel(parent) {}

void DetectionListModel::setObjects(const QList<TrackedObject>& objects, const QStringList& labels)
{
    const int oldCount = count();
    _labels = labels;

    int row = 0;
    for (const TrackedObject& object : objects) {
        while (row < count() && _objects[row].id < object.id) {
            _removeRow(row);
        }
        if (row < count() && _objects[row].id == object.id) {
            _objects[row] = object;
            emit dataChanged(index(row), index(row));
        } else {
            beginInsertRows(QModelIndex(), row, row);
            _objects.insert(row, object);
            endInsertRows();
        }
        ++row;
    }
    while (count() > row) {
        _removeRow(row);
    }
    if (count() != oldCount) {
        emit countChanged();
    }

    const int visibleCount = static_cast<int>(
        std::count_if(_objects.cbegin(), _objects.cend(), [](const TrackedObject& object) { return !object.lost; }));
    if (_visibleCount != visibleCount) {
        _visibleCount = visibleCount;
        emit visibleCountChanged();
    }
}

int DetectionListModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : count();
}

QVariant DetectionListModel::data(const QModelIndex& index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid)) {
        return QVariant();
    }
    const TrackedObject& object = _objects[index.row()];
    switch (role) {
        case ObjectIdRole:
            return object.id;
        case LabelRole:
            return _labels.value(object.classId);
        case ConfidenceRole:
            return object.confidence;
        case BoundingBoxRole:
            return object.rect;
        case LostRole:
            return object.lost;
        default:
            return QVariant();
    }
}

QHash<int, QByteArray> DetectionListModel::roleNames() const
{
    return {{ObjectIdRole, "objectId"},
            {LabelRole, "label"},
            {ConfidenceRole, "confidence"},
            {BoundingBoxRole, "boundingBox"},
            {LostRole, "lost"}};
}

void DetectionListModel::_removeRow(int row)
{
    beginRemoveRows(QModelIndex(), row, row);
    _objects.removeAt(row);
    endRemoveRows();
}
