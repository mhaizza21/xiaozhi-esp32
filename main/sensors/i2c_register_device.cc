#include "i2c_register_device.h"

#include <cstring>

MhaibotI2cRegisterDevice::MhaibotI2cRegisterDevice(i2c_master_bus_handle_t bus, uint8_t address)
    : bus_(bus), address_(address) {
}

esp_err_t MhaibotI2cRegisterDevice::Init() {
    if (initialized_) {
        return ESP_OK;
    }
    if (bus_ == nullptr) {
        return ESP_ERR_INVALID_STATE;
    }

    i2c_device_config_t cfg = {};
    cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    cfg.device_address = address_;
    cfg.scl_speed_hz = 400 * 1000;

    esp_err_t ret = i2c_master_bus_add_device(bus_, &cfg, &device_);
    if (ret == ESP_OK) {
        initialized_ = true;
    }
    return ret;
}

esp_err_t MhaibotI2cRegisterDevice::WriteReg(uint8_t reg, uint8_t value) {
    return WriteRegs(reg, &value, 1);
}

esp_err_t MhaibotI2cRegisterDevice::WriteRegs(uint8_t reg, const uint8_t* data, size_t length) {
    if (!initialized_) {
        return ESP_ERR_INVALID_STATE;
    }
    if (length > kMaxWriteBytes) {
        return ESP_ERR_INVALID_SIZE;
    }

    uint8_t buffer[1 + kMaxWriteBytes];
    buffer[0] = reg;
    if (length > 0) {
        std::memcpy(&buffer[1], data, length);
    }
    return i2c_master_transmit(device_, buffer, length + 1, kTimeoutMs);
}

esp_err_t MhaibotI2cRegisterDevice::ReadReg(uint8_t reg, uint8_t& value) {
    return ReadRegs(reg, &value, sizeof(value));
}

esp_err_t MhaibotI2cRegisterDevice::ReadRegs(uint8_t reg, uint8_t* data, size_t length) {
    if (!initialized_) {
        return ESP_ERR_INVALID_STATE;
    }
    return i2c_master_transmit_receive(device_, &reg, sizeof(reg), data, length, kTimeoutMs);
}
