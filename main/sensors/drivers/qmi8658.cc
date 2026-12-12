#include "qmi8658.h"

#include <esp_log.h>

#define TAG "Qmi8658"

namespace {
constexpr uint8_t kRegWhoAmI = 0x00;
constexpr uint8_t kRegCtrl2 = 0x03;   // accelerometer range / ODR
constexpr uint8_t kRegCtrl3 = 0x04;   // gyroscope range / ODR
constexpr uint8_t kRegCtrl7 = 0x08;   // sensor enable
constexpr uint8_t kRegTempL = 0x33;
constexpr uint8_t kRegAccXL = 0x35;

constexpr uint8_t kCtrl2Accel4g250Hz = 0x41;
constexpr uint8_t kCtrl3Gyro512dps250Hz = 0x55;
constexpr uint8_t kCtrl7EnableAccelGyro = 0x03;

constexpr float kAccelSensitivity4g = 8192.0f;
constexpr float kGyroSensitivity512dps = 64.0f;
constexpr float kTempSensitivity = 256.0f;

int16_t Le16(const uint8_t* data) {
    return static_cast<int16_t>((static_cast<uint16_t>(data[1]) << 8) | data[0]);
}
}  // namespace

Qmi8658Sensor::Qmi8658Sensor(i2c_master_bus_handle_t bus, uint8_t address)
    : device_(bus, address) {
}

esp_err_t Qmi8658Sensor::Initialize() {
    status_ = device_.Init();
    if (status_ != ESP_OK) {
        ESP_LOGW(TAG, "bus attach failed: %s", esp_err_to_name(status_));
        return status_;
    }

    uint8_t who_am_i = 0;
    status_ = device_.ReadReg(kRegWhoAmI, who_am_i);
    if (status_ != ESP_OK) {
        ESP_LOGW(TAG, "WHO_AM_I read failed: %s", esp_err_to_name(status_));
        return status_;
    }
    if (who_am_i != kExpectedWhoAmI) {
        // Keep going: the raw value is exposed through the diagnostic tool, and
        // a mismatch here is more useful as data than as a hard failure.
        ESP_LOGW(TAG, "unexpected WHO_AM_I 0x%02x (expected 0x%02x)", who_am_i, kExpectedWhoAmI);
    }

    status_ = device_.WriteReg(kRegCtrl2, kCtrl2Accel4g250Hz);
    if (status_ == ESP_OK) {
        status_ = device_.WriteReg(kRegCtrl3, kCtrl3Gyro512dps250Hz);
    }
    if (status_ == ESP_OK) {
        status_ = device_.WriteReg(kRegCtrl7, kCtrl7EnableAccelGyro);
    }

    ESP_LOGI(TAG, "initialization status: %s (who_am_i=0x%02x)", esp_err_to_name(status_), who_am_i);
    return status_;
}

bool Qmi8658Sensor::Read(MhaibotMotionSample& sample) {
    if (status_ != ESP_OK) {
        return false;
    }

    uint8_t identity[2] = {};
    esp_err_t ret = device_.ReadRegs(kRegWhoAmI, identity, sizeof(identity));
    if (ret != ESP_OK) {
        status_ = ret;
        return false;
    }

    uint8_t temperature[2] = {};
    ret = device_.ReadRegs(kRegTempL, temperature, sizeof(temperature));
    if (ret != ESP_OK) {
        status_ = ret;
        return false;
    }

    uint8_t motion[12] = {};
    ret = device_.ReadRegs(kRegAccXL, motion, sizeof(motion));
    if (ret != ESP_OK) {
        status_ = ret;
        return false;
    }

    sample.valid = true;
    sample.who_am_i = identity[0];
    sample.revision = identity[1];
    sample.temperature_c = static_cast<float>(Le16(temperature)) / kTempSensitivity;
    sample.accel_g[0] = static_cast<float>(Le16(&motion[0])) / kAccelSensitivity4g;
    sample.accel_g[1] = static_cast<float>(Le16(&motion[2])) / kAccelSensitivity4g;
    sample.accel_g[2] = static_cast<float>(Le16(&motion[4])) / kAccelSensitivity4g;
    sample.gyro_dps[0] = static_cast<float>(Le16(&motion[6])) / kGyroSensitivity512dps;
    sample.gyro_dps[1] = static_cast<float>(Le16(&motion[8])) / kGyroSensitivity512dps;
    sample.gyro_dps[2] = static_cast<float>(Le16(&motion[10])) / kGyroSensitivity512dps;
    return true;
}

void Qmi8658Sensor::Poll(uint32_t now_ms, MhaibotSensorSink& sink) {
    MhaibotMotionSample sample;
    if (Read(sample)) {
        sink.OnMotionSample(sample, now_ms);
    }
}
