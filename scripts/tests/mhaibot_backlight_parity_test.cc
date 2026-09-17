// Behavioral parity test: compiles the real, unmodified
// main/boards/common/backlight.cc against host stubs and checks that
// Backlight::RestoreBrightness() lands on exactly the value that the Freenove
// board's groggy wake ramp now targets (MhaiBotResolveSavedBrightness applied
// to the persisted display/brightness value, default 75).

#include <cassert>
#include <cstdint>

#include "backlight.h"
#include "mhaibot_interaction_model.h"
#include "settings.h"

namespace {

class ProbeBacklight : public Backlight {
public:
    uint8_t target() const { return target_brightness_; }
    void ResetRuntime(uint8_t value) {
        brightness_ = value;
        target_brightness_ = value;
    }

protected:
    void SetBrightnessImpl(uint8_t) override {}
};

// Mirrors SavedAwakeBrightness() in freenove-esp32s3-display-2.8-lcd.cc.
uint8_t BoardSavedAwakeBrightness() {
    Settings settings("display");
    return MhaiBotResolveSavedBrightness(settings.GetInt("brightness", 75));
}

void CheckStored(bool has_value, int32_t stored, uint8_t expected) {
    backlight_parity::has_stored_brightness = has_value;
    backlight_parity::stored_brightness = stored;
    backlight_parity::set_int_calls = 0;

    ProbeBacklight backlight;
    // Start from a runtime value different from every expectation so that
    // SetBrightness() never takes its "already at this value" early return.
    backlight.ResetRuntime(55);
    backlight.RestoreBrightness();

    assert(backlight.target() == expected);
    assert(BoardSavedAwakeBrightness() == expected);
    // Restoring must never rewrite the persisted preference.
    assert(backlight_parity::set_int_calls == 0);
    // The groggy ramp ends at the restored value whenever that value is at or
    // above the ramp floor (20); below the floor the ramp ends at 20 and
    // RestoreBrightness() then settles to the lower saved value.
    const uint8_t ramp_end = MhaiBotGroggyBrightness(5000, BoardSavedAwakeBrightness());
    assert(ramp_end == (expected < 20 ? 20 : expected));
}

}  // namespace

int main() {
    CheckStored(false, 0, 75);    // key absent -> default 75
    CheckStored(true, -5, 10);
    CheckStored(true, 0, 10);
    CheckStored(true, 1, 1);
    CheckStored(true, 30, 30);
    CheckStored(true, 75, 75);
    CheckStored(true, 80, 80);    // value read from the device NVS on 2026-09-16
    CheckStored(true, 100, 100);
    CheckStored(true, 150, 100);  // Backlight::SetBrightness clamps above 100
    return 0;
}
