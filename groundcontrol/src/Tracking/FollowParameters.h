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
inline constexpr double kCameraAspectRatio = 4.0 / 3.0;  ///< Width by height of the picture of the same camera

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

/// Following ends after flying backward for this many meters without a pause. The camera does not see what is behind
/// the vehicle, so the operator must look again.
inline constexpr double kFollowMaxBackwardDistance = 20.0;
inline constexpr int kFollowBackwardPauseMs = 2000;   ///< A shorter stop does not count as a pause
inline constexpr double kFollowBackwardNotice = 0.1;  ///< The operator is warned above this speed, m/s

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
    double aspectRatio = kCameraAspectRatio;

    // Turning towards the object
    double yawGain = 1.0;            ///< Turn rate per angle, 1/s
    double yawDeadbandDeg = 3.0;     ///< Smaller angles are ignored
    double maxYawRateDeg = 30.0;     ///< deg/s
    double maxYawAccelDeg = 60.0;    ///< deg/s^2
    double angleSmoothingSec = 0.1;  ///< Time constant of the low-pass filter

    // Keeping the distance. The error is relative to the start: 0.5 means that the distance is 50 % too long, and -0.5
    // that the box is 50 % too high. An approaching object is much more urgent than one that leaves, and the height of
    // its box grows faster than its distance shrinks.
    double distanceGain = 4.0;             ///< Speed per error, m/s
    double backwardGain = 8.0;             ///< The same for flying backward
    double distanceDeadband = 0.08;        ///< Smaller errors are ignored
    double maxForwardSpeed = 3.0;          ///< m/s
    double maxBackwardSpeed = 3.0;         ///< m/s
    double maxAcceleration = 1.0;          ///< m/s^2, for getting faster
    double maxBackwardAcceleration = 1.5;  ///< m/s^2, for getting faster while flying backward
    double maxDeceleration = 3.0;          ///< m/s^2, for getting slower
    double heightSmoothingSec = 0.3;       ///< Time constant of the low-pass filter
    double backwardSmoothingSec = 0.2;     ///< The same for flying backward
    /// No object comes so close from one picture to the next that its box grows by more than this factor. A larger box
    /// is probably wrong and must not make the vehicle fly backward.
    double maxBoxGrowth = 1.3;
    /// The height of an object that is too near and cut off is unknown. It is assumed to grow by this factor per
    /// second, so that the vehicle gets slowly faster until the whole object is visible again.
    double cutOffGrowth = 0.03;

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
