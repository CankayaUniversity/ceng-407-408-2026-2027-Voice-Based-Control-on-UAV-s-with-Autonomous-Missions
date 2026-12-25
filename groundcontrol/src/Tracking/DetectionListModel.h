#pragma once

#include <QtCore/QAbstractListModel>
#include <QtCore/QList>
#include <QtCore/QStringList>
#include <QtQmlIntegration/QtQmlIntegration>

#include "TrackingTypes.h"

/// \brief Exposes the detected objects to QML.
///
/// Updates change existing rows in place, so the items showing them are reused instead of being recreated for every
/// analyzed frame.
class DetectionListModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("")
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Role
    {
        LabelRole = Qt::UserRole + 1,
        ConfidenceRole,   ///< Score in [0.0, 1.0]
        BoundingBoxRole,  ///< QRectF in normalized [0.0, 1.0] video coordinates
    };

    explicit DetectionListModel(QObject* parent = nullptr);

    int count() const { return static_cast<int>(_detections.size()); }

    /// labels is indexed by Detection::classId.
    void setDetections(const QList<Detection>& detections, const QStringList& labels);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

signals:
    void countChanged();

private:
    QList<Detection> _detections;
    QStringList _labels;
};
