#include "DetectionListModel.h"

#include <algorithm>

DetectionListModel::DetectionListModel(QObject* parent) : QAbstractListModel(parent) {}

void DetectionListModel::setDetections(const QList<Detection>& detections, const QStringList& labels)
{
    const qsizetype oldCount = _detections.size();
    const qsizetype newCount = detections.size();
    _labels = labels;

    if (newCount < oldCount) {
        beginRemoveRows(QModelIndex(), static_cast<int>(newCount), static_cast<int>(oldCount) - 1);
        _detections.resize(newCount);
        endRemoveRows();
    }
    const qsizetype keptCount = std::min(oldCount, newCount);
    if (keptCount > 0) {
        std::copy_n(detections.begin(), keptCount, _detections.begin());
        emit dataChanged(index(0), index(static_cast<int>(keptCount) - 1));
    }
    if (newCount > oldCount) {
        beginInsertRows(QModelIndex(), static_cast<int>(oldCount), static_cast<int>(newCount) - 1);
        _detections = detections;
        endInsertRows();
    }
    if (newCount != oldCount) {
        emit countChanged();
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
    const Detection& detection = _detections[index.row()];
    switch (role) {
        case LabelRole:
            return _labels.value(detection.classId);
        case ConfidenceRole:
            return detection.confidence;
        case BoundingBoxRole:
            return detection.rect;
        default:
            return QVariant();
    }
}

QHash<int, QByteArray> DetectionListModel::roleNames() const
{
    return {{LabelRole, "label"}, {ConfidenceRole, "confidence"}, {BoundingBoxRole, "boundingBox"}};
}
