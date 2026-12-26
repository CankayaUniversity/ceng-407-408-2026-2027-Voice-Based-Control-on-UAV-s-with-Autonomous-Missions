#pragma once

#include <QtCore/QList>
#include <QtCore/QString>

#include "MissionIntent.h"

/// Recognizes the English and Turkish commands for object detection and tracking.
namespace TrackingCommandMatcher {

/// Appends the command if the complete clause is one. The clause must be in lower case.
bool matchClause(const QString& clause, int vehicleId, QList<MissionIntent>& intents);

}  // namespace TrackingCommandMatcher
