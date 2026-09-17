// Host stub of esp_timer.h (plus ESP_ERROR_CHECK) for mhaibot_backlight_parity_test.cc.
// Timers never fire, so SetBrightness() only records its target.
#pragma once

using esp_err_t = int;
#define ESP_OK 0
#define ESP_ERROR_CHECK(x) ((void)(x))

using esp_timer_handle_t = void*;
using esp_timer_cb_t = void (*)(void* arg);
enum esp_timer_dispatch_t { ESP_TIMER_TASK };

struct esp_timer_create_args_t {
    esp_timer_cb_t callback;
    void* arg;
    esp_timer_dispatch_t dispatch_method;
    const char* name;
    bool skip_unhandled_events;
};

inline esp_err_t esp_timer_create(const esp_timer_create_args_t*, esp_timer_handle_t* out) {
    static int dummy = 0;
    *out = &dummy;
    return ESP_OK;
}
inline esp_err_t esp_timer_start_periodic(esp_timer_handle_t, unsigned long long) { return ESP_OK; }
inline esp_err_t esp_timer_stop(esp_timer_handle_t) { return ESP_OK; }
inline esp_err_t esp_timer_delete(esp_timer_handle_t) { return ESP_OK; }
