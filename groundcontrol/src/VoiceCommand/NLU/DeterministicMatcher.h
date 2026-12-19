#pragma once

#include "IntentParserInterface.h"

/// Matches only complete, supported command clauses; never executes a partial transcript.
class DeterministicMatcher : public IntentParserInterface
{
public:
    bool initialize(const NluConfig& config) override;
    NluConfig config() const override;
    IntentParseResult parse(const QString& transcript, const VehicleStateSnapshot& vehicleState = {}) override;
    QString backendName() const override;
    NluEngineType engineType() const override;

private:
    static QString normalizeCommand(const QString& transcript, bool turkishCasing);
    static MissionIntent makeIntent(VoiceCommandAction action, const QString& summary, int vehicleId,
                                    const QVariantMap& parameters = {});
    static bool matchClause(const QString& clause, const VehicleStateSnapshot& state, QList<MissionIntent>& intents);

    NluConfig _config;
};
