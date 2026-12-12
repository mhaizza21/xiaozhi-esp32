#include "sensor_interpret.h"

#include <cmath>

namespace {
constexpr float kRadToDeg = 57.2957795f;

float Magnitude3(float x, float y, float z) {
    return std::sqrt((x * x) + (y * y) + (z * z));
}
}  // namespace

const char* MhaibotSensorEventName(MhaibotSensorEvent event) {
    switch (event) {
        case MhaibotSensorEvent::kNone:              return "none";
        case MhaibotSensorEvent::kTouchTap:          return "touch_tap";
        case MhaibotSensorEvent::kTouchPet:          return "touch_pet";
        case MhaibotSensorEvent::kTouchStartle:      return "touch_startle";
        case MhaibotSensorEvent::kMotionShake:       return "motion_shake";
        case MhaibotSensorEvent::kMotionImpact:      return "motion_impact";
        case MhaibotSensorEvent::kMotionPickup:      return "motion_pickup";
        case MhaibotSensorEvent::kMotionSettled:     return "motion_settled";
        case MhaibotSensorEvent::kPostureChanged:    return "posture_changed";
        case MhaibotSensorEvent::kPresenceDetected:  return "presence_detected";
        case MhaibotSensorEvent::kPresenceCleared:   return "presence_cleared";
    }
    return "unknown";
}

MhaibotMotionContext MhaibotInterpretMotion(const MhaibotMotionSample& sample) {
    MhaibotMotionContext context;
    if (!sample.valid) {
        return context;
    }

    context.valid = true;
    context.accel_magnitude_g = Magnitude3(sample.accel_g[0], sample.accel_g[1], sample.accel_g[2]);
    context.gyro_magnitude_dps = Magnitude3(sample.gyro_dps[0], sample.gyro_dps[1], sample.gyro_dps[2]);
    context.roll_deg = std::atan2(sample.accel_g[1], sample.accel_g[2]) * kRadToDeg;
    context.pitch_deg =
        std::atan2(-sample.accel_g[0], Magnitude3(sample.accel_g[1], sample.accel_g[2], 0.0f)) * kRadToDeg;

    context.low_gravity = context.accel_magnitude_g < 0.35f;
    context.impact_like_motion = context.accel_magnitude_g > 1.8f;
    context.shake_like_motion = context.gyro_magnitude_dps > 180.0f || context.impact_like_motion;
    context.moving = context.gyro_magnitude_dps > 25.0f || std::fabs(context.accel_magnitude_g - 1.0f) > 0.18f;
    context.tilted = std::fabs(context.roll_deg) > 50.0f || std::fabs(context.pitch_deg) > 50.0f;
    context.stable = !context.moving && context.accel_magnitude_g > 0.75f && context.accel_magnitude_g < 1.25f;

    if (context.low_gravity) {
        context.posture = "lifted_or_freefall";
        context.primary_event = "low_gravity";
        context.suggested_face = "startled";
    } else if (sample.accel_g[2] < -0.75f) {
        context.posture = "face_down";
        context.primary_event = "face_down";
        context.suggested_face = "concerned";
    } else if (std::fabs(sample.accel_g[0]) > 0.75f || std::fabs(sample.accel_g[1]) > 0.75f) {
        context.posture = "side_or_strong_tilt";
        context.primary_event = context.shake_like_motion ? "shake_like_motion" : "tilted";
        context.suggested_face = context.shake_like_motion ? "startled" : "attentive";
    } else {
        context.posture = "upright";
        context.primary_event =
            context.shake_like_motion ? "shake_like_motion" : (context.moving ? "moving" : "stable");
        context.suggested_face =
            context.shake_like_motion ? "startled" : (context.moving ? "attentive" : "neutral");
    }

    if (context.impact_like_motion) {
        context.primary_event = "impact_like_motion";
        context.suggested_face = "startled";
    }

    return context;
}

const char* MhaibotTimeBucket(int hour) {
    if (hour < 0 || hour > 23) {
        return "unknown";
    }
    if (hour < 6) {
        return "night";
    }
    if (hour < 12) {
        return "morning";
    }
    if (hour < 18) {
        return "afternoon";
    }
    return "evening";
}

bool MhaibotMotionEventDetector::CooldownExpired(uint32_t last_ms, uint32_t cooldown_ms,
                                                 uint32_t now_ms) const {
    return now_ms - last_ms >= cooldown_ms;
}

MhaibotSensorEvent MhaibotMotionEventDetector::Update(const MhaibotMotionContext& context,
                                                      uint32_t now_ms) {
    if (!context.valid) {
        return MhaibotSensorEvent::kNone;
    }

    // Track how long the board has been moving or still, independently of which
    // event ends up winning this tick.
    if (context.moving) {
        if (!was_moving_) {
            moving_since_ms_ = now_ms;
            settle_pending_ = true;
        }
        still_since_ms_ = now_ms;
    } else if (was_moving_) {
        still_since_ms_ = now_ms;
    }
    was_moving_ = context.moving;

    // Posture candidate tracking with a hold time.
    if (context.posture != candidate_posture_) {
        candidate_posture_ = context.posture;
        candidate_since_ms_ = now_ms;
    }

    if (context.impact_like_motion &&
        (!has_impact_ || CooldownExpired(last_impact_ms_, config_.impact_cooldown_ms, now_ms))) {
        last_impact_ms_ = now_ms;
        has_impact_ = true;
        return MhaibotSensorEvent::kMotionImpact;
    }

    if (context.low_gravity &&
        (!has_pickup_ || CooldownExpired(last_pickup_ms_, config_.pickup_cooldown_ms, now_ms))) {
        last_pickup_ms_ = now_ms;
        has_pickup_ = true;
        return MhaibotSensorEvent::kMotionPickup;
    }

    // An impact is the stronger reading of the same physical event, so while
    // the impact flag is set a shake must not slip through its own cooldown.
    if (context.shake_like_motion && !context.impact_like_motion &&
        (!has_shake_ || CooldownExpired(last_shake_ms_, config_.shake_cooldown_ms, now_ms))) {
        last_shake_ms_ = now_ms;
        has_shake_ = true;
        return MhaibotSensorEvent::kMotionShake;
    }

    if (candidate_posture_ != posture_ &&
        now_ms - candidate_since_ms_ >= config_.posture_hold_ms) {
        posture_ = candidate_posture_;
        return MhaibotSensorEvent::kPostureChanged;
    }

    if (settle_pending_ && !context.moving &&
        now_ms - still_since_ms_ >= config_.settle_delay_ms) {
        settle_pending_ = false;
        return MhaibotSensorEvent::kMotionSettled;
    }

    return MhaibotSensorEvent::kNone;
}

void MhaibotMotionEventDetector::Reset() {
    posture_ = "unknown";
    candidate_posture_ = "unknown";
    candidate_since_ms_ = 0;
    last_impact_ms_ = 0;
    last_shake_ms_ = 0;
    last_pickup_ms_ = 0;
    moving_since_ms_ = 0;
    still_since_ms_ = 0;
    has_impact_ = false;
    has_shake_ = false;
    has_pickup_ = false;
    was_moving_ = false;
    settle_pending_ = false;
}

MhaibotSensorEvent MhaibotPresenceDebouncer::Update(bool raw_present, uint32_t now_ms) {
    if (!seeded_) {
        seeded_ = true;
        raw_present_ = raw_present;
        raw_since_ms_ = now_ms;
        last_change_ms_ = now_ms;
    } else if (raw_present != raw_present_) {
        raw_present_ = raw_present;
        raw_since_ms_ = now_ms;
    }

    const uint32_t held_ms = now_ms - raw_since_ms_;

    if (!present_ && raw_present_ && held_ms >= config_.confirm_ms) {
        present_ = true;
        last_change_ms_ = now_ms;
        return MhaibotSensorEvent::kPresenceDetected;
    }

    if (present_ && !raw_present_ && held_ms >= config_.clear_ms) {
        present_ = false;
        last_change_ms_ = now_ms;
        return MhaibotSensorEvent::kPresenceCleared;
    }

    return MhaibotSensorEvent::kNone;
}

void MhaibotPresenceDebouncer::Reset() {
    present_ = false;
    raw_present_ = false;
    raw_since_ms_ = 0;
    last_change_ms_ = 0;
    seeded_ = false;
}
