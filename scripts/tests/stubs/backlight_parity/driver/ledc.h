// Host stub of driver/ledc.h for mhaibot_backlight_parity_test.cc.
#pragma once

#include <cstdint>

#include "driver/gpio.h"
#include "esp_timer.h"

enum ledc_mode_t { LEDC_LOW_SPEED_MODE };
enum ledc_timer_bit_t { LEDC_TIMER_10_BIT = 10 };
enum ledc_timer_t { LEDC_TIMER_0 };
enum ledc_clk_cfg_t { LEDC_AUTO_CLK };
enum ledc_channel_t { LEDC_CHANNEL_0 };
enum ledc_intr_type_t { LEDC_INTR_DISABLE };

struct ledc_timer_config_t {
    ledc_mode_t speed_mode;
    ledc_timer_bit_t duty_resolution;
    ledc_timer_t timer_num;
    uint32_t freq_hz;
    ledc_clk_cfg_t clk_cfg;
    bool deconfigure;
};

struct ledc_channel_flags_t {
    bool output_invert;
};

struct ledc_channel_config_t {
    int gpio_num;
    ledc_mode_t speed_mode;
    ledc_channel_t channel;
    ledc_intr_type_t intr_type;
    ledc_timer_t timer_sel;
    uint32_t duty;
    int hpoint;
    ledc_channel_flags_t flags;
};

inline esp_err_t ledc_timer_config(const ledc_timer_config_t*) { return ESP_OK; }
inline esp_err_t ledc_channel_config(const ledc_channel_config_t*) { return ESP_OK; }
inline esp_err_t ledc_stop(ledc_mode_t, ledc_channel_t, uint32_t) { return ESP_OK; }
inline esp_err_t ledc_set_duty(ledc_mode_t, ledc_channel_t, uint32_t) { return ESP_OK; }
inline esp_err_t ledc_update_duty(ledc_mode_t, ledc_channel_t) { return ESP_OK; }
