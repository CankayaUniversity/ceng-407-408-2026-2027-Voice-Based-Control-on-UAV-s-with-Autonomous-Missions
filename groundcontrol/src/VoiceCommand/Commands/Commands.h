#pragma once

#include <QtCore/QMetaObject>
#include <QtCore/QPointer>

#include "VoiceCommandInterface.h"

class QGeoCoordinate;

/// Shared parameter validation and vehicle limit helpers for built-in voice commands.
namespace CommandHelpers {
/// Checks the one-based QGC mission item number.
bool validWaypointNumber(const QVariant& value);

/// Returns true if value converts to a finite number strictly greater than 0 and at most maxValue.
bool positiveNumberInRange(const QVariant& value, double maxValue);

/// Reads a positive finite vehicle parameter value, or returns NaN if missing or non-positive.
double positiveVehicleParam(Vehicle* vehicle, const QString& name);

/// Tightens current upper bound with candidate when candidate is positive and finite.
double tightenLimit(double current, double candidate);
}  // namespace CommandHelpers

/// Base implementation for built-in voice commands providing vehicle checks, ACK tracking, and cancellation helpers.
class Command : public VoiceCommandInterface
{
public:
    /// Stores the parsed intent defining action, parameters, and optional target vehicle ID.
    explicit Command(const MissionIntent& intent) : _intent(intent) {}

    /// Disconnects any active MAVLink command ACK listener.
    ~Command() override;

    /// Validates static intent parameters before execution; overridden by parameterized commands.
    virtual bool hasValidParameters() const { return true; }

    bool checkSequencePreCondition(Vehicle* vehicle, bool, QString* reason = nullptr) const override
    {
        return checkAvailable(vehicle, reason);
    }

    /// Returns true if a tracked MAVLink command ACK reported failure after dispatch.
    bool isFailed(Vehicle* vehicle) const override;

    /// Stops tracking any pending MAVLink command ACK when the command is cancelled.
    void cancel(Vehicle* vehicle) override;

protected:
    /// Writes message to reason (if non-null) and returns false as a pre-condition failure helper.
    static bool failPreCondition(QString* reason, const QString& message);

    /// Resolves the target Vehicle from _intent.targetVehicleId or falls back to the active vehicle.
    Vehicle* targetVehicle() const;

    /// Verifies vehicle non-null, targetVehicleId match, and an active primary communication link.
    bool checkAvailable(Vehicle* vehicle, QString* reason) const;

    /// Verifies checkAvailable() plus guided-mode capability and firmware plugin availability.
    bool checkGuided(Vehicle* vehicle, QString* reason) const;

    /// Resolve a mission item or the current position at flight altitude, including guided distance limits.
    bool resolveGuidedTarget(Vehicle* vehicle, QGeoCoordinate& target, double radius, QString* reason) const;

    /// Convenience wrapper around checkAvailable(vehicle, nullptr).
    bool available(Vehicle* vehicle) const;

    /// Convenience wrapper around checkGuided(vehicle, nullptr).
    bool guided(Vehicle* vehicle) const;

    /// Returns true if this command was already dispatched to vehicle and the vehicle remains available.
    bool dispatchedTo(Vehicle* vehicle) const;

    /// Records the vehicle to which this command was dispatched.
    void dispatched(Vehicle* vehicle);

    /// Roll back a synchronous dispatch failure before the queue attempts cancellation.
    void resetDispatch();

    /// Pauses an active airborne maneuver via vehicle->pauseVehicle() if supported and still flying.
    void pauseIfFlying(Vehicle* vehicle) const;

    /// Returns the MAVLink command ID expected in ACK responses for guided altitude/heading changes.
    static MAV_CMD guidedChangeAckCommand(Vehicle* vehicle);

    /// Subscribes to Vehicle::mavCommandResult to track acceptance or rejection of command.
    void watchForAck(Vehicle* vehicle, MAV_CMD command);

    /// Returns true after dispatch once no ACK is pending or the tracked ACK was accepted.
    bool acknowledgedBy(Vehicle* vehicle) const;

    /// Intent payload (action, parameters, target vehicle) associated with this command instance.
    MissionIntent _intent;

    /// Vehicle instance to which this command was dispatched.
    QPointer<Vehicle> _vehicle;

    /// True once execute() has dispatched the command to _vehicle.
    bool _dispatched = false;

private:
    /// Signal connection to Vehicle::mavCommandResult while awaiting command ACK.
    QMetaObject::Connection _ackConnection;

    /// True when watchForAck() armed an asynchronous MAVLink ACK expectation.
    bool _awaitingAck = false;

    /// True when the awaited MAVLink ACK reported MAV_RESULT_ACCEPTED.
    bool _ackAccepted = false;

    /// True when the awaited MAVLink ACK reported an error or rejection.
    bool _ackFailed = false;
};
