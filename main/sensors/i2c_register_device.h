#ifndef MHAIBOT_I2C_REGISTER_DEVICE_H
#define MHAIBOT_I2C_REGISTER_DEVICE_H

#include <driver/i2c_master.h>
#include <esp_err.h>

#include <cstddef>
#include <cstdint>

// Minimal register-oriented I2C helper for optional sensors.
//
// Unlike boards/common/I2cDevice this never aborts: every call returns an
// esp_err_t so a missing or wrongly-strapped chip degrades to "unavailable"
// instead of taking the firmware down.
class MhaibotI2cRegisterDevice {
public:
    MhaibotI2cRegisterDevice(i2c_master_bus_handle_t bus, uint8_t address);

    esp_err_t Init();
    esp_err_t WriteReg(uint8_t reg, uint8_t value);
    esp_err_t WriteRegs(uint8_t reg, const uint8_t* data, size_t length);
    esp_err_t ReadReg(uint8_t reg, uint8_t& value);
    esp_err_t ReadRegs(uint8_t reg, uint8_t* data, size_t length);

    bool initialized() const { return initialized_; }
    uint8_t address() const { return address_; }

private:
    static constexpr int kTimeoutMs = 100;
    static constexpr size_t kMaxWriteBytes = 16;

    i2c_master_bus_handle_t bus_;
    i2c_master_dev_handle_t device_ = nullptr;
    uint8_t address_;
    bool initialized_ = false;
};

#endif  // MHAIBOT_I2C_REGISTER_DEVICE_H
