#include "mhaibot_sensor_hub.h"

#include "sensor_interpret.h"

#include <esp_log.h>
#include <esp_timer.h>

#include <cmath>

#define TAG "MhaibotSensorHub"

namespace {
constexpr int64_t kTouchFreshWindowMs = 5 * 1000;

void AddEspError(cJSON* json, const char* key, esp_err_t status) {
    cJSON_AddStringToObject(json, key, esp_err_to_name(status));
}

void AddFloat(cJSON* json, const char* key, float value) {
    cJSON_AddNumberToObject(json, key, std::isfinite(value) ? value : 0.0f);
}

int64_t NowMs() {
    return esp_timer_get_time() / 1000;
}
}  // namespace

MhaibotSensorHub::MhaibotSensorHub(i2c_master_bus_handle_t i2c_bus)
    : motion_(i2c_bus), rtc_(i2c_bus) {
}

void MhaibotSensorHub::InitializeMotion() {
    if (motion_.Initialize() == ESP_OK) {
        manager_.AddSource(&motion_);
    }
}

void MhaibotSensorHub::InitializeRtc() {
    if (rtc_.Initialize() == ESP_OK) {
        manager_.AddSource(&rtc_);
        SeedSystemClockFromRtc();
    }
}

void MhaibotSensorHub::InitializePir(const PirSensor::Config& config) {
    if (pir_.Initialize(config) == ESP_OK) {
        pir_configured_ = true;
        manager_.AddSource(&pir_);
    }
}

void MhaibotSensorHub::StartSampling() {
    manager_.Start();
}

void MhaibotSensorHub::SetTouchInitialized(bool lvgl_registered) {
    touch_.initialized = true;
    touch_.lvgl_registered = lvgl_registered;
    touch_.last_event = lvgl_registered ? "lvgl_registered" : "driver_initialized";
    touch_.last_event_us = esp_timer_get_time();
}

void MhaibotSensorHub::RecordTouchEvent(const char* event_name) {
    touch_.initialized = true;
    touch_.last_event = event_name ? event_name : "unknown";
    touch_.event_count++;
    touch_.last_event_us = esp_timer_get_time();
}

MhaibotSensorSnapshot MhaibotSensorHub::SnapshotOrDirectRead() {
    MhaibotSensorSnapshot snapshot = manager_.GetSnapshot();

    if (!snapshot.motion_sample.valid) {
        MhaibotMotionSample sample;
        if (motion_.Read(sample)) {
            snapshot.motion_sample = sample;
            snapshot.motion_context = MhaibotInterpretMotion(sample);
        }
    }
    if (!snapshot.rtc_time.valid) {
        MhaibotRtcTime time;
        if (rtc_.Read(time)) {
            snapshot.rtc_time = time;
        }
    }
    return snapshot;
}

cJSON* MhaibotSensorHub::GetStatusJson() {
    cJSON* json = cJSON_CreateObject();
    cJSON_AddStringToObject(json, "board_sensor_profile", "waveshare-esp32-s3-touch-lcd-1.69");
    cJSON_AddBoolToObject(json, "touch_initialized", touch_.initialized);
    cJSON_AddBoolToObject(json, "touch_lvgl_registered", touch_.lvgl_registered);
    AddEspError(json, "motion_status", motion_.status());
    AddEspError(json, "rtc_status", rtc_.status());
    cJSON_AddBoolToObject(json, "sampling_task_running", manager_.running());
    cJSON_AddBoolToObject(json, "pir_ready", pir_configured_ && pir_.available());
    cJSON_AddBoolToObject(json, "camera_ready", false);
    cJSON_AddStringToObject(
        json, "pir_note",
        pir_configured_ ? "PIR source configured by the board."
                        : "PIR driver is built but no GPIO is assigned; define MHAIBOT_PIR_GPIO in the board config to enable it.");
    cJSON_AddStringToObject(
        json, "camera_note",
        "Integration point only; camera module and pin map are not selected yet. See sensors/camera_source.h.");
    return json;
}

cJSON* MhaibotSensorHub::GetMotionJson() {
    MhaibotMotionSample sample;
    bool ok = motion_.Read(sample);
    cJSON* json = cJSON_CreateObject();
    cJSON_AddBoolToObject(json, "valid", ok);
    AddEspError(json, "status", motion_.status());
    if (!ok) {
        return json;
    }

    cJSON_AddNumberToObject(json, "who_am_i", sample.who_am_i);
    cJSON_AddNumberToObject(json, "revision", sample.revision);
    AddFloat(json, "temperature_c", sample.temperature_c);

    cJSON* accel = cJSON_CreateObject();
    AddFloat(accel, "x_g", sample.accel_g[0]);
    AddFloat(accel, "y_g", sample.accel_g[1]);
    AddFloat(accel, "z_g", sample.accel_g[2]);
    cJSON_AddItemToObject(json, "accelerometer", accel);

    cJSON* gyro = cJSON_CreateObject();
    AddFloat(gyro, "x_dps", sample.gyro_dps[0]);
    AddFloat(gyro, "y_dps", sample.gyro_dps[1]);
    AddFloat(gyro, "z_dps", sample.gyro_dps[2]);
    cJSON_AddItemToObject(json, "gyroscope", gyro);
    return json;
}

cJSON* MhaibotSensorHub::GetRtcJson() {
    MhaibotRtcTime time;
    bool ok = rtc_.Read(time);
    cJSON* json = cJSON_CreateObject();
    cJSON_AddBoolToObject(json, "valid", ok);
    AddEspError(json, "status", rtc_.status());
    if (!ok) {
        return json;
    }

    cJSON_AddBoolToObject(json, "clock_integrity_ok", time.clock_integrity_ok);
    cJSON_AddNumberToObject(json, "year", time.year);
    cJSON_AddNumberToObject(json, "month", time.month);
    cJSON_AddNumberToObject(json, "day", time.day);
    cJSON_AddNumberToObject(json, "weekday", time.weekday);
    cJSON_AddNumberToObject(json, "hour", time.hour);
    cJSON_AddNumberToObject(json, "minute", time.minute);
    cJSON_AddNumberToObject(json, "second", time.second);
    return json;
}

cJSON* MhaibotSensorHub::GetTouchJson() {
    cJSON* json = cJSON_CreateObject();
    const int64_t now_us = esp_timer_get_time();
    const int64_t age_ms = touch_.last_event_us > 0 ? (now_us - touch_.last_event_us) / 1000 : -1;
    const MhaibotSensorSnapshot snapshot = manager_.GetSnapshot();

    cJSON_AddBoolToObject(json, "initialized", touch_.initialized);
    cJSON_AddBoolToObject(json, "lvgl_registered", touch_.lvgl_registered);
    cJSON_AddStringToObject(json, "last_event", touch_.last_event.c_str());
    cJSON_AddNumberToObject(json, "event_count", touch_.event_count);
    cJSON_AddNumberToObject(json, "last_event_age_ms", static_cast<double>(age_ms));
    cJSON_AddBoolToObject(json, "recent", age_ms >= 0 && age_ms <= kTouchFreshWindowMs);
    cJSON_AddBoolToObject(json, "touch_point_valid", snapshot.touch_sample.valid);
    cJSON_AddBoolToObject(json, "touched_now", snapshot.touch_sample.touched);
    cJSON_AddNumberToObject(json, "x", snapshot.touch_sample.x);
    cJSON_AddNumberToObject(json, "y", snapshot.touch_sample.y);
    cJSON_AddStringToObject(json, "note",
                            "Widget-level touch handling stays in LVGL; gesture events (tap, pet, startle) come from the sampling task.");
    return json;
}

cJSON* MhaibotSensorHub::GetInteractionContextJson() {
    const MhaibotSensorSnapshot snapshot = SnapshotOrDirectRead();
    const MhaibotMotionContext& motion_context = snapshot.motion_context;

    const int64_t now_us = esp_timer_get_time();
    const int64_t touch_age_ms = touch_.last_event_us > 0 ? (now_us - touch_.last_event_us) / 1000 : -1;
    const bool recent_touch = touch_age_ms >= 0 && touch_age_ms <= kTouchFreshWindowMs;

    cJSON* json = cJSON_CreateObject();
    cJSON_AddStringToObject(json, "schema", "mhaibot.sensor_interaction_context.v2");
    cJSON_AddBoolToObject(json, "motion_valid", motion_context.valid);
    cJSON_AddBoolToObject(json, "rtc_valid", snapshot.rtc_time.valid);
    cJSON_AddBoolToObject(json, "touch_recent", recent_touch);
    cJSON_AddBoolToObject(json, "sampling_task_running", manager_.running());
    AddEspError(json, "motion_status", motion_.status());
    AddEspError(json, "rtc_status", rtc_.status());

    cJSON* motion = cJSON_CreateObject();
    cJSON_AddStringToObject(motion, "posture", motion_context.posture.c_str());
    cJSON_AddStringToObject(motion, "primary_event", motion_context.primary_event.c_str());
    cJSON_AddStringToObject(motion, "suggested_face", motion_context.suggested_face.c_str());
    cJSON_AddBoolToObject(motion, "stable", motion_context.stable);
    cJSON_AddBoolToObject(motion, "tilted", motion_context.tilted);
    cJSON_AddBoolToObject(motion, "moving", motion_context.moving);
    cJSON_AddBoolToObject(motion, "shake_like_motion", motion_context.shake_like_motion);
    cJSON_AddBoolToObject(motion, "impact_like_motion", motion_context.impact_like_motion);
    cJSON_AddBoolToObject(motion, "low_gravity", motion_context.low_gravity);
    AddFloat(motion, "accel_magnitude_g", motion_context.accel_magnitude_g);
    AddFloat(motion, "gyro_magnitude_dps", motion_context.gyro_magnitude_dps);
    AddFloat(motion, "roll_deg", motion_context.roll_deg);
    AddFloat(motion, "pitch_deg", motion_context.pitch_deg);
    cJSON_AddItemToObject(json, "motion", motion);

    cJSON* touch = cJSON_CreateObject();
    cJSON_AddBoolToObject(touch, "initialized", touch_.initialized);
    cJSON_AddBoolToObject(touch, "lvgl_registered", touch_.lvgl_registered);
    cJSON_AddBoolToObject(touch, "recent", recent_touch);
    cJSON_AddStringToObject(touch, "last_event", touch_.last_event.c_str());
    cJSON_AddNumberToObject(touch, "event_count", touch_.event_count);
    cJSON_AddNumberToObject(touch, "last_event_age_ms", static_cast<double>(touch_age_ms));
    cJSON_AddItemToObject(json, "touch", touch);

    cJSON* rtc = cJSON_CreateObject();
    cJSON_AddBoolToObject(rtc, "valid", snapshot.rtc_time.valid);
    if (snapshot.rtc_time.valid) {
        cJSON_AddBoolToObject(rtc, "clock_integrity_ok", snapshot.rtc_time.clock_integrity_ok);
        cJSON_AddNumberToObject(rtc, "hour", snapshot.rtc_time.hour);
        cJSON_AddStringToObject(rtc, "time_bucket", MhaibotTimeBucket(snapshot.rtc_time.hour));
    }
    cJSON_AddItemToObject(json, "rtc", rtc);

    cJSON* presence = cJSON_CreateObject();
    cJSON_AddBoolToObject(presence, "valid", snapshot.presence.valid);
    cJSON_AddBoolToObject(presence, "present", snapshot.presence.present);
    cJSON_AddStringToObject(presence, "source", pir_configured_ ? "pir" : "none");
    cJSON_AddItemToObject(json, "presence", presence);

    cJSON* last_event = cJSON_CreateObject();
    cJSON_AddStringToObject(last_event, "name", MhaibotSensorEventName(snapshot.last_event));
    cJSON_AddNumberToObject(last_event, "count", snapshot.event_count);
    cJSON_AddNumberToObject(last_event, "age_ms",
                            snapshot.timestamp_ms > 0
                                ? static_cast<double>(NowMs() - snapshot.timestamp_ms)
                                : -1.0);
    cJSON_AddItemToObject(json, "last_event", last_event);

    cJSON_AddStringToObject(json, "behavior_boundary",
                            "Read-only context. Face changes are driven by the event listeners on the board, not by this call.");
    cJSON_AddStringToObject(json, "future_inputs",
                            "PIR reports through presence; a camera can report through the same field later without changing MCP callers.");
    return json;
}
