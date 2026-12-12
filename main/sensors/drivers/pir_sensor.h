#ifndef MHAIBOT_PIR_SENSOR_H
#define MHAIBOT_PIR_SENSOR_H

#include "sensor_interpret.h"
#include "sensor_types.h"

#include <driver/gpio.h>
#include <esp_err.h>

// Generic digital presence sensor (HC-SR501 / AM312 style PIR).
//
// No board assigns a GPIO to this yet. A board opts in by defining
// MHAIBOT_PIR_GPIO in its config.h and constructing this source; nothing here
// touches a pin until Initialize() is called with a real GPIO number.
//
// Wiring note carried over from the vault: PIR modules are usually 5V parts
// with a 3.3V-safe output, but the module must be checked before it is wired to
// an S3 pin, and the pin must not collide with the LCD, touch, I2C or the
// extension header.
class PirSensor : public MhaibotSensorSource {
public:
    struct Config {
        gpio_num_t gpio = GPIO_NUM_NC;
        // Most PIR modules idle low and pulse high on motion.
        bool active_high = true;
        bool pull_down = true;
        MhaibotPresenceDebouncer::Config debounce{};
        uint32_t poll_interval_ms = 100;
    };

    PirSensor() = default;

    esp_err_t Initialize(const Config& config);

    bool present() const { return debouncer_.present(); }
    esp_err_t status() const { return status_; }

    // MhaibotSensorSource
    const char* name() const override { return "pir"; }
    bool available() const override { return status_ == ESP_OK; }
    uint32_t poll_interval_ms() const override { return config_.poll_interval_ms; }
    void Poll(uint32_t now_ms, MhaibotSensorSink& sink) override;

private:
    Config config_{};
    MhaibotPresenceDebouncer debouncer_;
    esp_err_t status_ = ESP_ERR_NOT_FOUND;
};

#endif  // MHAIBOT_PIR_SENSOR_H
