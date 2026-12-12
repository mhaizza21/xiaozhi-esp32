#ifndef MHAIBOT_TOUCH_SOURCE_H
#define MHAIBOT_TOUCH_SOURCE_H

#include "mhaibot_interaction_model.h"
#include "sensor_types.h"

#include <esp_lcd_touch.h>

// Turns the CST816T panel into a Mhaibot sensor source.
//
// The panel handle is owned by esp_lvgl_port, which reads it from the LVGL
// task. Opening a second I2C device on the same chip would race with that, so
// this source reads the LVGL input device instead, under the LVGL port lock,
// and only classifies the resulting points.
//
// Emitted events: startle (three quick taps in one spot), pet (a stroke across
// the pet zone), and tap (a short press that was neither of those).
//
// A tap is held back until the startle window has passed with no further press,
// so the first two taps of a startle do not each fire a tap event first.
class MhaiBotTouchSource : public MhaibotSensorSource {
public:
    struct Config {
        // A press shorter than this, with little movement, counts as a tap.
        uint32_t tap_max_duration_ms = 400;
        uint16_t tap_max_drift_px = 20;
        uint32_t poll_interval_ms = 20;  // 50 Hz; the gesture detectors need edges.
    };

    MhaiBotTouchSource() = default;
    explicit MhaiBotTouchSource(const Config& config) : config_(config) {}

    // Call once the LVGL port has an input device registered.
    void SetReady(bool ready) { ready_ = ready; }

    // MhaibotSensorSource
    const char* name() const override { return "cst816t"; }
    bool available() const override { return ready_; }
    uint32_t poll_interval_ms() const override { return config_.poll_interval_ms; }
    void Poll(uint32_t now_ms, MhaibotSensorSink& sink) override;

private:
    // Reads the current LVGL pointer state. Returns false if LVGL has no input
    // device yet or the lock could not be taken this tick.
    bool ReadPoint(bool& touched, uint16_t& x, uint16_t& y);

    Config config_{};
    MhaiBotPetGestureDetector pet_gesture_;
    MhaiBotStartleTapDetector startle_tap_;
    bool ready_ = false;
    bool was_touched_ = false;
    bool gesture_consumed_press_ = false;
    bool tap_pending_ = false;
    uint32_t tap_pending_ms_ = 0;
    uint32_t press_started_ms_ = 0;
    uint16_t press_x_ = 0;
    uint16_t press_y_ = 0;
};

#endif  // MHAIBOT_TOUCH_SOURCE_H
