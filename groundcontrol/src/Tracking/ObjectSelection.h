#pragma once

#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QRectF>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtQmlIntegration/QtQmlIntegration>

#include "TrackingTypes.h"

/// \brief The object chosen by the user.
///
/// The selection belongs to the number of the object, so it never moves to another object by itself. It is kept while
/// the object is lost, and removed when the object is forgotten.
class ObjectSelection : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("")
    /// Number of the selected object, 0 if nothing is selected.
    Q_PROPERTY(int objectId READ objectId NOTIFY changed)
    Q_PROPERTY(State state READ state NOTIFY changed)
    Q_PROPERTY(QString label READ label NOTIFY changed)
    /// Normalized [0.0, 1.0] video coordinates. Only a guess while the object is lost.
    Q_PROPERTY(QRectF boundingBox READ boundingBox NOTIFY changed)

public:
    enum class State
    {
        None,  ///< Nothing is selected
        Visible,
        Lost,  ///< The position is a guess and must not be followed
    };
    Q_ENUM(State)

    explicit ObjectSelection(QObject* parent = nullptr);

    int objectId() const { return _selected.id; }

    State state() const;

    QString label() const { return _labels.value(_selected.classId); }

    QRectF boundingBox() const { return _selected.rect; }

    /// Selects a known object instead of the current one, or removes the selection if it is already selected.
    /// Does nothing if the object has been forgotten in the meantime.
    Q_INVOKABLE void toggle(int objectId);

    Q_INVOKABLE void clear();

    /// Sets all known objects. labels is indexed by TrackedObject::classId.
    void setObjects(const QList<TrackedObject>& objects, const QStringList& labels);

signals:
    /// Another object was selected, or the selected object was updated. While an object is selected, this is emitted
    /// for every analyzed frame.
    void changed();

private:
    void _select(int objectId);

    QList<TrackedObject> _objects;
    QStringList _labels;
    TrackedObject _selected;
};
