#pragma once

#include <QtCore/QAbstractListModel>
#include <QtCore/QList>
#include <QtCore/QStringList>
#include <QtQmlIntegration/QtQmlIntegration>

#include "TrackingTypes.h"

/// \brief Exposes the detected objects to QML.
///
/// Every object keeps its own row until it is forgotten, so the item showing it stays the same.
class DetectionListModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("")
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    /// Number of objects that are not lost.
    Q_PROPERTY(int visibleCount READ visibleCount NOTIFY visibleCountChanged)

public:
    enum Role
    {
        ObjectIdRole = Qt::UserRole + 1,
        LabelRole,
        ConfidenceRole,   ///< Score in [0.0, 1.0]
        BoundingBoxRole,  ///< QRectF in normalized [0.0, 1.0] video coordinates
        LostRole,         ///< True if the object is remembered but not visible
    };

    explicit DetectionListModel(QObject* parent = nullptr);

    int count() const { return static_cast<int>(_objects.size()); }

    int visibleCount() const { return _visibleCount; }

    /// objects must be ordered by number. labels is indexed by TrackedObject::classId.
    void setObjects(const QList<TrackedObject>& objects, const QStringList& labels);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

signals:
    void countChanged();
    void visibleCountChanged();

private:
    void _removeRow(int row);

    QList<TrackedObject> _objects;
    QStringList _labels;
    int _visibleCount = 0;
};
