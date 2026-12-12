#ifndef MHAIBOT_SENSOR_INTERPRET_H
#define MHAIBOT_SENSOR_INTERPRET_H

// Pure interpretation logic for the Mhaibot sensor layer: no ESP-IDF, no
// FreeRTOS, no LVGL. Everything here is a deterministic function of its inputs
// plus an explicit monotonic millisecond timestamp, so it is unit testable on a
// host compiler.

#include "sensor_types.h"

#include <cstdint>

// Classifies one IMU sample into posture / motion labels.
MhaibotMotionContext MhaibotInterpretMotion(const MhaibotMotionSample& sample);

// "night" / "morning" / "afternoon" / "evening", or "unknown" for a bad hour.
const char* MhaibotTimeBucket(int hour);

// Turns a stream of interpreted motion contexts into discrete events.
//
// At most one event is reported per Update() call, in priority order:
// impact > pickup > shake > posture change > settled. Each event type has its
// own cooldown so a single physical bump does not spam the behavior layer.
class MhaibotMotionEventDetector {
public:
    struct Config {
        uint32_t impact_cooldown_ms = 1500;
        uint32_t shake_cooldown_ms = 1200;
        uint32_t pickup_cooldown_ms = 2000;
        // A posture must be observed continuously for this long before the
        // change is reported, so a wobble on the way down is not a change.
        uint32_t posture_hold_ms = 400;
        // How long the board must stay non-moving before "settled" fires.
        uint32_t settle_delay_ms = 800;
    };

    MhaibotMotionEventDetector() = default;
    explicit MhaibotMotionEventDetector(const Config& config) : config_(config) {}

    MhaibotSensorEvent Update(const MhaibotMotionContext& context, uint32_t now_ms);
    void Reset();

    const std::string& posture() const { return posture_; }
    const Config& config() const { return config_; }

private:
    bool CooldownExpired(uint32_t last_ms, uint32_t cooldown_ms, uint32_t now_ms) const;

    Config config_{};
    std::string posture_ = "unknown";
    std::string candidate_posture_ = "unknown";
    uint32_t candidate_since_ms_ = 0;
    uint32_t last_impact_ms_ = 0;
    uint32_t last_shake_ms_ = 0;
    uint32_t last_pickup_ms_ = 0;
    uint32_t moving_since_ms_ = 0;
    uint32_t still_since_ms_ = 0;
    bool has_impact_ = false;
    bool has_shake_ = false;
    bool has_pickup_ = false;
    bool was_moving_ = false;
    bool settle_pending_ = false;
};

// Debounces a binary presence input (PIR today) into detected / cleared events.
//
// `confirm_ms` guards against a single noisy high pulse; `clear_ms` keeps
// presence latched through the gaps between PIR retriggers.
class MhaibotPresenceDebouncer {
public:
    struct Config {
        uint32_t confirm_ms = 200;
        uint32_t clear_ms = 3000;
    };

    MhaibotPresenceDebouncer() = default;
    explicit MhaibotPresenceDebouncer(const Config& config) : config_(config) {}

    MhaibotSensorEvent Update(bool raw_present, uint32_t now_ms);
    void Reset();

    bool present() const { return present_; }
    uint32_t last_change_ms() const { return last_change_ms_; }

private:
    Config config_{};
    bool present_ = false;
    bool raw_present_ = false;
    uint32_t raw_since_ms_ = 0;
    uint32_t last_change_ms_ = 0;
    bool seeded_ = false;
};

#endif  // MHAIBOT_SENSOR_INTERPRET_H
