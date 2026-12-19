#pragma once

#include <QtCore/QList>
#include <QtCore/QString>
#include <functional>
#include <map>

#include "MissionIntent.h"
#include "VehicleStateSnapshot.h"

/// Deterministic Neuro-Symbolic HTN layer expanding Phase 2 single-UAV composite goals
/// against VehicleStateSnapshot while passing atomic commands through 1-to-1.
class GoalExpander
{
public:
    static constexpr double kDefaultTakeoffAltitudeM = 10.0;

    struct Options
    {
        double defaultTakeoffAltitudeM = kDefaultTakeoffAltitudeM;
    };

    using ExpansionRule = std::function<void(const MissionIntent& intent, VehicleStateSnapshot& projectedState,
                                             const Options& options, QList<MissionIntent>& outSequence)>;

    GoalExpander();
    explicit GoalExpander(const Options& options);

    void registerRule(VoiceCommandAction action, ExpansionRule rule);
    bool hasRule(VoiceCommandAction action) const;
    const Options& options() const;

    QList<MissionIntent> expand(const MissionIntent& intent, const VehicleStateSnapshot& vehicleState) const;
    QList<MissionIntent> expand(const QList<MissionIntent>& rawIntents, const VehicleStateSnapshot& vehicleState) const;

    static QList<MissionIntent> expandIntents(const QList<MissionIntent>& rawIntents,
                                              const VehicleStateSnapshot& vehicleState);
    static QList<MissionIntent> expandIntents(const QList<MissionIntent>& rawIntents,
                                              const VehicleStateSnapshot& vehicleState, const Options& options);
    static QString formatDisplaySummary(const MissionIntent& intent);

private:
    void _registerDefaultSingleUavRules();

    static void _expandAtomic(const MissionIntent& intent, VehicleStateSnapshot& projectedState, const Options& options,
                              QList<MissionIntent>& outSequence);
    static void _expandAirborneCompositeGoal(const MissionIntent& intent, VehicleStateSnapshot& projectedState,
                                             const Options& options, QList<MissionIntent>& outSequence);
    static void _applyProjectedStateEffect(const MissionIntent& intent, VehicleStateSnapshot& projectedState);

    Options _options;
    std::map<VoiceCommandAction, ExpansionRule> _rules;
};
