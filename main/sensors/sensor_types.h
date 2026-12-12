#ifndef MHAIBOT_SENSOR_TYPES_H
#define MHAIBOT_SENSOR_TYPES_H

// Pure value types and interfaces for the Mhaibot sensor layer.
//
// This header deliberately avoids ESP-IDF, FreeRTOS and LVGL includes so the
// interpretation logic built on top of it can be compiled and unit tested on a
// host machine (see scripts/tests/sensor_interpret_test.cc).

#include <cstdint>
#include <string>

// ---------------------------------------------------------------------------
// Raw samples
// ---------------------------------------------------------------------------

struct MhaibotMotionSample {
    bool valid = false;
    float accel_g[3] = {0.0f, 0.0f, 0.0f};
    float gyro_dps[3] = {0.0f, 0.0f, 0.0f};
    float temperature_c = 0.0f;
    uint8_t who_am_i = 0;
    uint8_t revision = 0;
};

struct MhaibotRtcTime {
    bool valid = false;
    bool clock_integrity_ok = false;
    int year = 0;
    int month = 0;
    int day = 0;
    int weekday = 0;
    int hour = 0;
    int minute = 0;
    int second = 0;
};

struct MhaibotTouchStatus {
    bool initialized = false;
    bool lvgl_registered = false;
    std::string last_event = "not_observed";
    uint32_t event_count = 0;
    int64_t last_event_us = 0;
};

// Latest raw touch point. Filled by whichever touch source the board provides.
struct MhaibotTouchSample {
    bool valid = false;
    bool touched = false;
    uint16_t x = 0;
    uint16_t y = 0;
};

// Presence-style binary sensors (PIR today, radar/ToF later).
struct MhaibotPresenceSample {
    bool valid = false;
    bool present = false;
    uint32_t last_change_ms = 0;
};

// ---------------------------------------------------------------------------
// Interpreted motion context
// ---------------------------------------------------------------------------

struct MhaibotMotionContext {
    bool valid = false;
    float accel_magnitude_g = 0.0f;
    float gyro_magnitude_dps = 0.0f;
    float roll_deg = 0.0f;
    float pitch_deg = 0.0f;
    bool stable = false;
    bool tilted = false;
    bool moving = false;
    bool shake_like_motion = false;
    bool impact_like_motion = false;
    bool low_gravity = false;
    std::string posture = "unknown";
    std::string primary_event = "unavailable";
    std::string suggested_face = "neutral";
};

// ---------------------------------------------------------------------------
// Events
// ---------------------------------------------------------------------------

enum class MhaibotSensorEvent {
    kNone,
    kTouchTap,
    kTouchPet,
    kTouchStartle,
    kMotionShake,
    kMotionImpact,
    kMotionPickup,
    kMotionSettled,
    kPostureChanged,
    kPresenceDetected,
    kPresenceCleared,
};

const char* MhaibotSensorEventName(MhaibotSensorEvent event);

struct MhaibotSensorEventInfo {
    MhaibotSensorEvent event = MhaibotSensorEvent::kNone;
    // Monotonic milliseconds since boot, as seen by the sampling task.
    uint32_t timestamp_ms = 0;
    // Posture at the time the event fired ("upright", "face_down", ...).
    std::string posture = "unknown";
    // Source that produced the event ("imu", "touch", "pir", ...).
    std::string source = "unknown";
};

// ---------------------------------------------------------------------------
// Source / sink interfaces
// ---------------------------------------------------------------------------

// A sink receives whatever a source managed to sample this tick. Sources call
// only the methods that apply to them, so adding a PIR or a camera later does
// not change any existing source.
class MhaibotSensorSink {
public:
    virtual ~MhaibotSensorSink() = default;

    virtual void OnMotionSample(const MhaibotMotionSample& sample, uint32_t now_ms) = 0;
    virtual void OnRtcTime(const MhaibotRtcTime& time, uint32_t now_ms) = 0;
    virtual void OnTouchSample(const MhaibotTouchSample& sample, uint32_t now_ms) = 0;
    virtual void OnPresenceSample(const MhaibotPresenceSample& sample, uint32_t now_ms) = 0;
    // For events a source detects by itself (touch gestures, for example).
    virtual void OnEvent(MhaibotSensorEvent event, const char* source, uint32_t now_ms) = 0;
};

// One pollable sensor. Implementations must be safe to call from the single
// sampling task and must not block for longer than a few milliseconds.
class MhaibotSensorSource {
public:
    virtual ~MhaibotSensorSource() = default;

    virtual const char* name() const = 0;
    virtual bool available() const = 0;
    // Desired period between Poll() calls. The manager honours it on a
    // best-effort basis using its own tick period as the resolution.
    virtual uint32_t poll_interval_ms() const = 0;
    virtual void Poll(uint32_t now_ms, MhaibotSensorSink& sink) = 0;
};

#endif  // MHAIBOT_SENSOR_TYPES_H
