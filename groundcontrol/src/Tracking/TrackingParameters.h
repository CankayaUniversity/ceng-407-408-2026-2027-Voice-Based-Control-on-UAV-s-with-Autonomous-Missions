#pragma once

/// All thresholds and times that decide when an object is numbered, lost and forgotten. This is the only place to
/// change them.

/// Detections with at least this confidence can become a new object.
inline constexpr float kHighConfidence = 0.40f;

/// Detections with at least this confidence can only continue a known object, e.g. while it is partly hidden.
inline constexpr float kLowConfidence = 0.15f;

/// An object gets its number after being detected in this many consecutive frames.
inline constexpr int kConfirmationHits = 3;

/// Two frames are enough if they are at least this far apart. Keeps the delay short when the frame rate drops.
inline constexpr int kConfirmationTimeMs = 250;

/// An undetected object is still reported as visible, at its predicted position, for this long.
inline constexpr int kCoastingTimeMs = 400;

/// An object that stays undetected for longer than this is forgotten, and its number is never used again.
inline constexpr int kLostTimeoutMs = 3000;

/// Weight of the newest confidence in the reported average. Keeps the displayed value from flickering.
inline constexpr float kConfidenceSmoothing = 0.3f;

/// \brief Parameters of one tracking session. Only tests need other values than the defaults.
struct TrackingParameters
{
    float highConfidence = kHighConfidence;
    float lowConfidence = kLowConfidence;
    int confirmationHits = kConfirmationHits;
    int confirmationTimeMs = kConfirmationTimeMs;
    int coastingTimeMs = kCoastingTimeMs;
    int lostTimeoutMs = kLostTimeoutMs;
    float confidenceSmoothing = kConfidenceSmoothing;
};
