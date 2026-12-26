#pragma once

#include <QtCore/QString>
#include <algorithm>
#include <array>
#include <string_view>

/// All values that decide how the vehicle follows an object, and which objects it can follow. This is the only place to
/// change them.

/// Horizontal field of view of the camera in degrees. This is the front camera of the simulated vehicle
/// (gz_x500_mono_cam). It must be changed for any other camera, otherwise the vehicle turns too fast or too slowly.
inline constexpr double kCameraHorizontalFovDeg = 99.7;

/// Classes that can be followed, named as in the label file of the model.
inline constexpr std::array<std::string_view, 7> kFollowableClasses = {
    "person", "bicycle", "car", "motorcycle", "bus", "truck", "sports ball",
};

inline bool isFollowableClass(const QString& label)
{
    return std::any_of(kFollowableClasses.cbegin(), kFollowableClasses.cend(), [&label](std::string_view name) {
        return label == QLatin1StringView(name.data(), static_cast<qsizetype>(name.size()));
    });
}

// Conditions for starting
inline constexpr double kFollowMinAltitude = 3.0;    ///< Meters above the takeoff position
inline constexpr double kFollowMinBoxHeight = 0.08;  ///< Relative to the picture. A smaller object is too far away.
inline constexpr double kFollowMaxBoxHeight = 0.60;  ///< Relative to the picture. A larger object is too close.

// Following ends after this time or at this distance from the start.
inline constexpr int kFollowMaxDurationMs = 120000;
inline constexpr double kFollowMaxDistance = 100.0;  ///< Meters

/// The vehicle waits this long for a lost object, standing still.
inline constexpr int kFollowLostTimeoutMs = 3000;

/// Interval of the velocity commands. PX4 leaves Offboard mode if it gets less than two per second.
inline constexpr int kFollowUpdateIntervalMs = 100;

/// PX4 accepts Offboard mode only after it has received velocity commands for about one second.
inline constexpr int kFollowPrepareMs = 1100;
inline constexpr int kFollowStartTimeoutMs = 4000;  ///< Starting is canceled after this time

/// Without telemetry for this long, the vehicle stands still. Heartbeats come once per second.
inline constexpr int kFollowTelemetryTimeoutMs = 2000;

/// The reported mode can be older than a mode request for this long after the request.
inline constexpr int kFollowModeDelayMs = 300;
inline constexpr int kFollowStopTimeoutMs = 6000;
inline constexpr int kFollowMaxHoldRequests = 3;

// Keeping the altitude
inline constexpr double kFollowAltitudeGain = 0.5;      ///< Vertical speed per error, 1/s
inline constexpr double kFollowMaxVerticalSpeed = 0.5;  ///< m/s

/// \brief Parameters of FollowControlLaw. Only tests need other values than the defaults.
struct FollowParameters
{
    double horizontalFovDeg = kCameraHorizontalFovDeg;

    // Turning towards the object
    double yawGain = 1.0;            ///< Turn rate per angle, 1/s
    double yawDeadbandDeg = 3.0;     ///< Smaller angles are ignored
    double maxYawRateDeg = 30.0;     ///< deg/s
    double maxYawAccelDeg = 60.0;    ///< deg/s^2
    double angleSmoothingSec = 0.1;  ///< Time constant of the low-pass filter

    // Keeping the distance. The error is the distance relative to the one at the start: 0.5 is 50 % too far away.
    double distanceGain = 4.0;        ///< Speed per error, m/s
    double distanceDeadband = 0.08;   ///< Smaller errors are ignored
    double maxForwardSpeed = 3.0;     ///< m/s
    double maxBackwardSpeed = 1.0;    ///< m/s, low because the camera does not see what is behind the vehicle
    double maxAcceleration = 1.0;     ///< m/s^2, for getting faster
    double maxDeceleration = 3.0;     ///< m/s^2, for getting slower
    double heightSmoothingSec = 0.3;  ///< Time constant of the low-pass filter

    /// The gain is reduced if the box was higher than this at the start (relative to the picture). The object is then
    /// so near that the same error means less distance, and the full gain would make the vehicle swing back and forth.
    double fullGainBoxHeight = 0.15;

    // Flying forward is of little use while the object is far from the center of the picture.
    double slowdownAngleDeg = 25.0;   ///< The forward speed is reduced above this angle...
    double noForwardAngleDeg = 40.0;  ///< ...and is zero from this angle on

    double edgeMargin = 0.01;         ///< A box this close to the edge of the picture is probably cut off
    int measurementTimeoutMs = 500;   ///< The vehicle stops if there is no new box for this long
    int maxUpdateIntervalMs = 200;    ///< A late update must not change the speed more than this time allows
};
