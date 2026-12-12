#include "pir_sensor.h"

#include <esp_log.h>

#define TAG "PirSensor"

esp_err_t PirSensor::Initialize(const Config& config) {
    config_ = config;
    debouncer_ = MhaibotPresenceDebouncer(config.debounce);

    if (config_.gpio == GPIO_NUM_NC) {
        status_ = ESP_ERR_NOT_FOUND;
        ESP_LOGI(TAG, "no GPIO assigned; PIR stays unavailable");
        return status_;
    }

    gpio_config_t io = {};
    io.pin_bit_mask = 1ULL << config_.gpio;
    io.mode = GPIO_MODE_INPUT;
    io.pull_down_en = config_.pull_down ? GPIO_PULLDOWN_ENABLE : GPIO_PULLDOWN_DISABLE;
    io.pull_up_en = config_.pull_down ? GPIO_PULLUP_DISABLE : GPIO_PULLUP_ENABLE;
    io.intr_type = GPIO_INTR_DISABLE;

    status_ = gpio_config(&io);
    ESP_LOGI(TAG, "GPIO%d initialization status: %s", static_cast<int>(config_.gpio),
             esp_err_to_name(status_));
    return status_;
}

void PirSensor::Poll(uint32_t now_ms, MhaibotSensorSink& sink) {
    if (status_ != ESP_OK) {
        return;
    }

    const int level = gpio_get_level(config_.gpio);
    const bool raw_present = config_.active_high ? (level != 0) : (level == 0);
    const MhaibotSensorEvent event = debouncer_.Update(raw_present, now_ms);

    MhaibotPresenceSample sample;
    sample.valid = true;
    sample.present = debouncer_.present();
    sample.last_change_ms = debouncer_.last_change_ms();
    sink.OnPresenceSample(sample, now_ms);

    if (event != MhaibotSensorEvent::kNone) {
        sink.OnEvent(event, name(), now_ms);
    }
}
