#include "mhaibot_touch_source.h"

#include <esp_lvgl_port.h>
#include <lvgl.h>

#include <cstdlib>

namespace {
// Never wait long for the LVGL lock: a missed tick is better than stalling the
// sampling task behind a full display refresh.
constexpr uint32_t kLvglLockTimeoutMs = 10;
}  // namespace

bool MhaiBotTouchSource::ReadPoint(bool& touched, uint16_t& x, uint16_t& y) {
    touched = false;
    x = 0;
    y = 0;

    if (!lvgl_port_lock(kLvglLockTimeoutMs)) {
        return false;
    }

    bool ok = false;
    lv_indev_t* indev = nullptr;
    while ((indev = lv_indev_get_next(indev)) != nullptr) {
        if (lv_indev_get_type(indev) != LV_INDEV_TYPE_POINTER) {
            continue;
        }
        lv_point_t point = {};
        lv_indev_get_point(indev, &point);
        touched = lv_indev_get_state(indev) == LV_INDEV_STATE_PRESSED;
        x = static_cast<uint16_t>(point.x < 0 ? 0 : point.x);
        y = static_cast<uint16_t>(point.y < 0 ? 0 : point.y);
        ok = true;
        break;
    }

    lvgl_port_unlock();
    return ok;
}

void MhaiBotTouchSource::Poll(uint32_t now_ms, MhaibotSensorSink& sink) {
    bool touched = false;
    uint16_t x = 0;
    uint16_t y = 0;
    if (!ReadPoint(touched, x, y)) {
        return;
    }

    MhaibotTouchSample sample;
    sample.valid = true;
    sample.touched = touched;
    sample.x = x;
    sample.y = y;
    sink.OnTouchSample(sample, now_ms);

    if (touched && !was_touched_) {
        press_started_ms_ = now_ms;
        press_x_ = x;
        press_y_ = y;
        gesture_consumed_press_ = false;
    }

    // Startle wins over pet: three sharp taps should not also read as a stroke.
    if (startle_tap_.Update(touched, x, y, now_ms)) {
        pet_gesture_.Reset();
        gesture_consumed_press_ = true;
        tap_pending_ = false;
        sink.OnEvent(MhaibotSensorEvent::kTouchStartle, name(), now_ms);
    } else if (pet_gesture_.Update(touched, x, y, now_ms)) {
        gesture_consumed_press_ = true;
        tap_pending_ = false;
        sink.OnEvent(MhaibotSensorEvent::kTouchPet, name(), now_ms);
    }

    if (!touched && was_touched_ && !gesture_consumed_press_) {
        const uint32_t duration_ms = now_ms - press_started_ms_;
        const int drift_x = std::abs(static_cast<int>(x) - static_cast<int>(press_x_));
        const int drift_y = std::abs(static_cast<int>(y) - static_cast<int>(press_y_));
        const bool short_press = duration_ms <= config_.tap_max_duration_ms;
        const bool steady = drift_x <= static_cast<int>(config_.tap_max_drift_px) &&
                            drift_y <= static_cast<int>(config_.tap_max_drift_px);
        if (short_press && steady) {
            tap_pending_ = true;
            tap_pending_ms_ = now_ms;
        }
    }

    // Only report the tap once the startle detector has had its full window to
    // claim the sequence.
    if (tap_pending_ && !touched && now_ms - tap_pending_ms_ >= MhaiBotStartleTapWindowMs()) {
        tap_pending_ = false;
        sink.OnEvent(MhaibotSensorEvent::kTouchTap, name(), now_ms);
    }

    was_touched_ = touched;
}
