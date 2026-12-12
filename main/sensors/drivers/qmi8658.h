#ifndef MHAIBOT_QMI8658_H
#define MHAIBOT_QMI8658_H

#include "i2c_register_device.h"
#include "sensor_types.h"

#include <driver/i2c_master.h>
#include <esp_err.h>

// QMI8658C 6-axis IMU (accelerometer + gyroscope) on the Waveshare
// ESP32-S3-Touch-LCD-1.69, I2C address 0x6B.
class Qmi8658Sensor : public MhaibotSensorSource {
public:
    static constexpr uint8_t kDefaultAddress = 0x6B;
    static constexpr uint8_t kExpectedWhoAmI = 0x05;

    Qmi8658Sensor(i2c_master_bus_handle_t bus, uint8_t address = kDefaultAddress);

    // Probes the chip and applies the default ranges (4g / 512dps @ 250Hz).
    esp_err_t Initialize();

    // One-shot read, also used by the diagnostic MCP tools.
    bool Read(MhaibotMotionSample& sample);

    esp_err_t status() const { return status_; }

    // MhaibotSensorSource
    const char* name() const override { return "qmi8658"; }
    bool available() const override { return status_ == ESP_OK; }
    uint32_t poll_interval_ms() const override { return poll_interval_ms_; }
    void Poll(uint32_t now_ms, MhaibotSensorSink& sink) override;

    void set_poll_interval_ms(uint32_t interval_ms) { poll_interval_ms_ = interval_ms; }

private:
    MhaibotI2cRegisterDevice device_;
    esp_err_t status_ = ESP_ERR_NOT_FOUND;
    uint32_t poll_interval_ms_ = 50;  // 20 Hz is enough for posture and shake.
};

#endif  // MHAIBOT_QMI8658_H
