#ifndef MHAIBOT_PCF85063_H
#define MHAIBOT_PCF85063_H

#include "i2c_register_device.h"
#include "sensor_types.h"

#include <driver/i2c_master.h>
#include <esp_err.h>

// PCF85063ATL real time clock, I2C address 0x51.
class Pcf85063Rtc : public MhaibotSensorSource {
public:
    static constexpr uint8_t kDefaultAddress = 0x51;

    Pcf85063Rtc(i2c_master_bus_handle_t bus, uint8_t address = kDefaultAddress);

    esp_err_t Initialize();

    bool Read(MhaibotRtcTime& time);
    // Writes the time back to the chip and clears the oscillator-stop flag.
    esp_err_t Write(const MhaibotRtcTime& time);

    // Pushes a valid RTC reading into the system clock (UTC). Returns false if
    // the RTC is unavailable, its integrity flag is set, or the year is
    // obviously unset (before 2024).
    bool ApplyToSystemClock();
    // Stores the current system clock into the RTC. Call after an SNTP sync.
    bool SaveFromSystemClock();

    esp_err_t status() const { return status_; }

    // MhaibotSensorSource
    const char* name() const override { return "pcf85063"; }
    bool available() const override { return status_ == ESP_OK; }
    uint32_t poll_interval_ms() const override { return poll_interval_ms_; }
    void Poll(uint32_t now_ms, MhaibotSensorSink& sink) override;

private:
    MhaibotI2cRegisterDevice device_;
    esp_err_t status_ = ESP_ERR_NOT_FOUND;
    // Wall-clock time only needs a coarse refresh; the behavior layer uses it
    // for day-part buckets, not for timing.
    uint32_t poll_interval_ms_ = 30 * 1000;
};

#endif  // MHAIBOT_PCF85063_H
