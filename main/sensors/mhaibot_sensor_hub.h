#ifndef MHAIBOT_SENSOR_HUB_H
#define MHAIBOT_SENSOR_HUB_H

#include "drivers/pcf85063.h"
#include "drivers/pir_sensor.h"
#include "drivers/qmi8658.h"
#include "sensor_manager.h"
#include "sensor_types.h"

#include <cJSON.h>
#include <driver/i2c_master.h>
#include <esp_err.h>

#include <cstdint>
#include <string>

// Board-facing facade over the Mhaibot sensor layer.
//
// The hub owns the concrete onboard sensors, registers them with the sampling
// manager, and renders the diagnostic JSON the MCP tools return. Interpretation
// lives in sensor_interpret.*, register access lives in drivers/*, and the
// sampling task lives in sensor_manager.*; this class only wires them together.
class MhaibotSensorHub {
public:
    explicit MhaibotSensorHub(i2c_master_bus_handle_t i2c_bus);

    // --- Bring-up, called from the board in Initialize() order ---
    void InitializeMotion();
    void InitializeRtc();
    // No-op unless the board passes a real GPIO. See drivers/pir_sensor.h.
    void InitializePir(const PirSensor::Config& config);
    // Starts the single sampling task once every source has been initialized.
    void StartSampling();

    void SetTouchInitialized(bool lvgl_registered);
    void RecordTouchEvent(const char* event_name);

    // Boards add their own touch source (the touch panel is owned by LVGL, so
    // the source has to live where the display does).
    void AddSource(MhaibotSensorSource* source) { manager_.AddSource(source); }
    void AddEventListener(MhaibotSensorEventHandler handler) {
        manager_.AddListener(std::move(handler));
    }

    // --- Direct reads, used by the diagnostic tools ---
    bool ReadMotion(MhaibotMotionSample& sample) { return motion_.Read(sample); }
    bool ReadRtcTime(MhaibotRtcTime& time) { return rtc_.Read(time); }

    // Seeds the system clock from the RTC at boot, and writes it back once the
    // network has provided a trustworthy time.
    bool SeedSystemClockFromRtc() { return rtc_.ApplyToSystemClock(); }
    bool SaveSystemClockToRtc() { return rtc_.SaveFromSystemClock(); }

    MhaibotSensorManager& manager() { return manager_; }
    MhaibotSensorSnapshot GetSnapshot() { return manager_.GetSnapshot(); }

    // --- MCP tool payloads ---
    cJSON* GetStatusJson();
    cJSON* GetMotionJson();
    cJSON* GetRtcJson();
    cJSON* GetTouchJson();
    cJSON* GetInteractionContextJson();

private:
    // Falls back to a direct read when the sampling task has not produced a
    // sample yet, so the tools stay useful before StartSampling().
    MhaibotSensorSnapshot SnapshotOrDirectRead();

    Qmi8658Sensor motion_;
    Pcf85063Rtc rtc_;
    PirSensor pir_;
    MhaibotSensorManager manager_;
    MhaibotTouchStatus touch_;
    bool pir_configured_ = false;
};

#endif  // MHAIBOT_SENSOR_HUB_H
