#pragma once

#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QVariantList>

#include "MissionIntent.h"

/// \brief Manages the operator confirmation intent buffer, step-level enable toggles,
/// approved-step filtering, and QML list projection.
class ConfirmationQueue : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(ConfirmationQueue)

public:
    explicit ConfirmationQueue(QObject* parent = nullptr);

    void setPending(const QList<MissionIntent>& intents, const QString& transcript);
    void toggle(int index);
    void clear();

    bool isEmpty() const { return _intents.isEmpty(); }

    const QList<MissionIntent>& intents() const { return _intents; }

    const QString& transcript() const { return _transcript; }

    QVariantList intentsVariant() const;
    QVariantList enabledVariant() const;
    int activeCount() const;
    QList<MissionIntent> approvedIntents() const;

signals:
    void changed();

private:
    void _updatePrerequisites();

    QList<MissionIntent> _intents;
    QList<bool> _enabled;
    QString _transcript;
};
