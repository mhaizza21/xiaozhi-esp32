#include "pcf85063.h"

#include <esp_log.h>

#include <ctime>
#include <sys/time.h>

#define TAG "Pcf85063"

namespace {
constexpr uint8_t kRegSeconds = 0x04;
constexpr uint8_t kClockIntegrityMask = 0x80;
// The RTC only stores a two digit year; anything before this means the chip has
// never been set and its reading must not overwrite the system clock.
constexpr int kMinTrustedYear = 2024;

uint8_t BcdToDec(uint8_t value) {
    return static_cast<uint8_t>(((value >> 4) * 10) + (value & 0x0f));
}

uint8_t DecToBcd(int value) {
    return static_cast<uint8_t>(((value / 10) << 4) | (value % 10));
}
}  // namespace

Pcf85063Rtc::Pcf85063Rtc(i2c_master_bus_handle_t bus, uint8_t address)
    : device_(bus, address) {
}

esp_err_t Pcf85063Rtc::Initialize() {
    status_ = device_.Init();
    ESP_LOGI(TAG, "initialization status: %s", esp_err_to_name(status_));
    return status_;
}

bool Pcf85063Rtc::Read(MhaibotRtcTime& time) {
    if (status_ != ESP_OK) {
        return false;
    }

    uint8_t data[7] = {};
    esp_err_t ret = device_.ReadRegs(kRegSeconds, data, sizeof(data));
    if (ret != ESP_OK) {
        status_ = ret;
        return false;
    }

    time.valid = true;
    time.clock_integrity_ok = (data[0] & kClockIntegrityMask) == 0;
    time.second = BcdToDec(data[0] & 0x7f);
    time.minute = BcdToDec(data[1] & 0x7f);
    time.hour = BcdToDec(data[2] & 0x3f);
    time.day = BcdToDec(data[3] & 0x3f);
    time.weekday = data[4] & 0x07;
    time.month = BcdToDec(data[5] & 0x1f);
    time.year = 2000 + BcdToDec(data[6]);
    return true;
}

esp_err_t Pcf85063Rtc::Write(const MhaibotRtcTime& time) {
    if (status_ != ESP_OK) {
        return status_;
    }
    if (time.year < 2000 || time.year > 2099) {
        return ESP_ERR_INVALID_ARG;
    }

    // Writing the seconds register with bit 7 clear also clears the oscillator
    // stop flag, which is how the chip reports that its time is not trustworthy.
    const uint8_t data[7] = {
        DecToBcd(time.second),
        DecToBcd(time.minute),
        DecToBcd(time.hour),
        DecToBcd(time.day),
        static_cast<uint8_t>(time.weekday & 0x07),
        DecToBcd(time.month),
        DecToBcd(time.year - 2000),
    };
    esp_err_t ret = device_.WriteRegs(kRegSeconds, data, sizeof(data));
    if (ret != ESP_OK) {
        status_ = ret;
    }
    return ret;
}

bool Pcf85063Rtc::ApplyToSystemClock() {
    MhaibotRtcTime time;
    if (!Read(time) || !time.clock_integrity_ok) {
        ESP_LOGW(TAG, "system clock not seeded from RTC (valid=%d integrity=%d)",
                 static_cast<int>(time.valid), static_cast<int>(time.clock_integrity_ok));
        return false;
    }
    if (time.year < kMinTrustedYear) {
        ESP_LOGW(TAG, "RTC year %d looks unset; leaving system clock alone", time.year);
        return false;
    }

    struct tm tm_time = {};
    tm_time.tm_year = time.year - 1900;
    tm_time.tm_mon = time.month - 1;
    tm_time.tm_mday = time.day;
    tm_time.tm_hour = time.hour;
    tm_time.tm_min = time.minute;
    tm_time.tm_sec = time.second;
    tm_time.tm_isdst = 0;

    const time_t epoch = mktime(&tm_time);
    if (epoch <= 0) {
        ESP_LOGW(TAG, "RTC reading did not convert to a valid epoch");
        return false;
    }

    struct timeval tv = {};
    tv.tv_sec = epoch;
    if (settimeofday(&tv, nullptr) != 0) {
        ESP_LOGW(TAG, "settimeofday failed");
        return false;
    }

    ESP_LOGI(TAG, "system clock seeded from RTC: %04d-%02d-%02d %02d:%02d:%02d", time.year,
             time.month, time.day, time.hour, time.minute, time.second);
    return true;
}

bool Pcf85063Rtc::SaveFromSystemClock() {
    if (status_ != ESP_OK) {
        return false;
    }

    time_t now = 0;
    ::time(&now);
    struct tm tm_time = {};
    gmtime_r(&now, &tm_time);
    if (tm_time.tm_year + 1900 < kMinTrustedYear) {
        ESP_LOGW(TAG, "system clock not synced yet; not writing the RTC");
        return false;
    }

    MhaibotRtcTime rtc_time;
    rtc_time.year = tm_time.tm_year + 1900;
    rtc_time.month = tm_time.tm_mon + 1;
    rtc_time.day = tm_time.tm_mday;
    rtc_time.weekday = tm_time.tm_wday;
    rtc_time.hour = tm_time.tm_hour;
    rtc_time.minute = tm_time.tm_min;
    rtc_time.second = tm_time.tm_sec;

    esp_err_t ret = Write(rtc_time);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "RTC write failed: %s", esp_err_to_name(ret));
        return false;
    }
    ESP_LOGI(TAG, "RTC updated from system clock");
    return true;
}

void Pcf85063Rtc::Poll(uint32_t now_ms, MhaibotSensorSink& sink) {
    MhaibotRtcTime time;
    if (Read(time)) {
        sink.OnRtcTime(time, now_ms);
    }
}
