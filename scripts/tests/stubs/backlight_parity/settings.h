// Host stub of main/settings.h for mhaibot_backlight_parity_test.cc.
// Models one NVS int32 key; GetInt returns the default when the key is absent,
// matching Settings::GetInt() in main/settings.cc.
#pragma once

#include <cstdint>
#include <string>

namespace backlight_parity {
inline bool has_stored_brightness = false;
inline int32_t stored_brightness = 0;
inline int set_int_calls = 0;
}  // namespace backlight_parity

class Settings {
public:
    explicit Settings(const std::string& ns, bool read_write = false)
        : ns_(ns), read_write_(read_write) {}

    int32_t GetInt(const std::string& key, int32_t default_value) {
        if (ns_ != "display" || key != "brightness" || !backlight_parity::has_stored_brightness) {
            return default_value;
        }
        return backlight_parity::stored_brightness;
    }

    // Counts writes to a read-write handle (a write on a read-only handle is a
    // no-op with a warning in main/settings.cc).
    void SetInt(const std::string&, int32_t) {
        if (read_write_) {
            ++backlight_parity::set_int_calls;
        }
    }

private:
    std::string ns_;
    bool read_write_;
};
