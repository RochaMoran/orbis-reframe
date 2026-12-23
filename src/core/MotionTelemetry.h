#pragma once

#include <orbis-core/stab/Motion.h> // orbiscore::MotionTrack

#include <optional>

// A clip's lean and G-forces at any moment of its video, for the overlays:
// orbiscore::BuildMotion's track (100 values a second, already smoothed), read
// between its values on a straight line. Where the IMU has no samples there
// is no data (where only the G-forces are missing, the lean is still given); the track's ends hold
// for one step, so the last frame of a video the IMU stops a sample short of is still covered.
class MotionTelemetry {
public:
    struct Values {
        double leanDeg = 0.0;  // positive leaning right, 0 upright
        double lateralG = 0.0; // across the travel, positive toward the right
        double forwardG = 0.0; // along the travel, positive speeding up
        // Was the direction of travel found (orbiscore::MotionTrack::travelFit)?
        // Where the clip hardly turns it wasn't, and the G-forces are along
        // and across the camera's forward, which may point any way: they
        // aren't shown then.
        bool travelKnown = true;
        // Were the G-forces recorded? A timelapse that records the camera's
        // orientation alone, without an accelerometer, has the lean but not
        // these (0 then).
        bool gKnown = true;
    };

    MotionTelemetry() = default;
    explicit MotionTelemetry(orbiscore::MotionTrack track);

    bool isEmpty() const { return m_track.empty(); }
    // The way the vehicle travels as a view's yaw, degrees
    // (orbiscore::MotionTrack::travelYawDeg); nullopt where it wasn't found.
    std::optional<double> travelYawDeg() const
    {
        return m_track.travelFit > 0.0 ? std::optional(m_track.travelYawDeg) : std::nullopt;
    }
    // The values at `sourceMs` of the clip's video, nullopt where there's no
    // data.
    std::optional<Values> at(double sourceMs) const;

private:
    // Sample `i`'s values, nullopt where it has none.
    std::optional<Values> sample(size_t i) const;

    orbiscore::MotionTrack m_track;
};
