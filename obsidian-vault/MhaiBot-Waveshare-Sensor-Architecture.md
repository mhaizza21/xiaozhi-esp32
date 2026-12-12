# MhaiBot Waveshare S3 Touch LCD 1.69 - Sensor Architecture

Date: 2026-09-04
Branch: `feature/mhaibot-waveshare-sensor-architecture`
Base commit: `f343b08` (Add Mhaibot sensor interaction context)

## Why this slice

The first sensor slice could only answer questions when something asked it: the
MCP tools each did a fresh I2C read, nothing sampled in the background, the touch
panel fed nothing but LVGL, and PIR/camera were strings in a JSON blob rather
than code. This slice turns that into a layered sensor subsystem the robot can
actually feel with, and leaves a real seam for PIR and camera.

## Layering

| Layer | Files | Depends on |
|---|---|---|
| Types + interfaces | `main/sensors/sensor_types.h` | nothing (pure C++17) |
| Interpretation | `main/sensors/sensor_interpret.{h,cc}` | types only |
| Register I/O | `main/sensors/i2c_register_device.{h,cc}` | ESP-IDF I2C |
| Drivers | `main/sensors/drivers/{qmi8658,pcf85063,pir_sensor}.{h,cc}` | I2C helper, types |
| Sampling | `main/sensors/sensor_manager.{h,cc}` | FreeRTOS, interpretation |
| Facade | `main/sensors/mhaibot_sensor_hub.{h,cc}` | all of the above, cJSON |
| Board glue | `main/boards/waveshare/esp32-s3-touch-lcd-1.69/mhaibot_touch_source.{h,cc}` | LVGL, interaction model |

The two lowest layers have no ESP-IDF dependency, which is what makes the host
unit test possible.

## Decisions worth remembering

1. **Touch is read through LVGL, not through a second I2C device.**
   `esp_lvgl_port` owns the `esp_lcd_touch` handle and polls it from the LVGL
   task. A parallel I2C device on the same chip would race with it. The source
   takes the LVGL port lock with a 10 ms timeout and reads the input device
   instead; a missed tick is cheaper than stalling behind a display refresh.

2. **One sampling task, not one per sensor.** `mhai_sensors` ticks at 20 ms and
   polls each source at its own interval (IMU 50 ms, touch 20 ms, RTC 30 s,
   PIR 100 ms). Adding a sensor costs no extra task and no extra stack.

3. **Impact outranks shake.** A hard bump sets both flags. Letting the shake
   branch fire during the impact cooldown produced a second event for one
   physical bump, so shake is now suppressed whenever the impact flag is set.
   This was caught by the host test, not by reading the code.

4. **A tap is held back for the startle window.** The startle gesture is three
   quick taps; emitting a tap event on each of the first two would have made the
   face flicker before the startle landed.

5. **Sensor events only touch the face while idle.** During a chat turn the
   application owns the display; a bump on the desk must not interrupt it.

6. **The RTC seeds the system clock, with guards.** Only when the
   oscillator-stop flag is clear and the stored year is 2024 or later. Ninety
   seconds after boot the firmware writes the clock back, so a device that got
   online keeps good time across power cycles.

7. **PIR and camera got interfaces, not pins.** The PIR driver is built and
   inert until a board defines `MHAIBOT_PIR_GPIO`. The camera file holds the
   intended shape and a checklist, and no code. This keeps the earlier decision
   in [[MhaiBot-Sensor-Integration-Plan]] intact: no GPIO is assigned before the
   real module and the extension header are checked.

## Done

- Split the 386-line sensor hub into types / interpretation / I2C helper /
  drivers / sampling task / facade
- `MhaibotSensorSource` + `MhaibotSensorSink` interfaces, so a new sensor is an
  implementation rather than an edit to existing code
- `MhaibotSensorManager`: one sampling task, mutex-guarded snapshot, listener
  dispatch, per-source intervals
- Motion event detector with per-event cooldowns and posture hold time
- Presence debouncer (confirm + latch) for PIR-style inputs
- QMI8658 driver with WHO_AM_I probe; PCF85063 driver with read, write, system
  clock seed and save-back
- CST816T gesture source wired into the existing pet / startle detectors
- Sensor events mapped to faces on the board, guarded by device state
- Battery level through `AdcBatteryMonitor` on GPIO1 (ADC1 CH0, 2:1 divider)
- New MCP tool `self.sensors.sync_rtc_from_system`; interaction context bumped to
  schema `v2` with presence and last-event fields
- Host unit test `scripts/tests/sensor_interpret_test.cc` +
  `scripts/tests/test_sensor_interpret.py` (13 test groups, `-Wall -Wextra -Werror`)
- Board README rewritten with the architecture, the event table and the boundary
- Carried the Windows `idf.py` invocation fix into this branch, because the build
  cannot run on this machine without it

## Not done

- No firmware flash, no hardware run
- No IMU INT1 (GPIO38) or RTC INT (GPIO39) interrupt path; both are polled
- No PIR GPIO assigned, no PIR module wired
- No camera driver, module choice or pin map
- No buzzer output, no SYS_OUT (GPIO40) power-button read
- Battery divider ratio (200k/100k) is taken from the "VBAT = VADC x 3" note and
  has not been checked against a measured voltage
- No servo or neck motion involvement in this branch
- Audio stays on `DummyAudioCodec` here; the I2S/MAX98357A work lives on
  `feature/mhaibot-eye-animation-framework` and was deliberately left there

## Validation status

| Item | Method | Status |
|---|---|---|
| Interpretation logic | host unit test, gcc 13, `-Werror` | PASS |
| Firmware build | `python scripts/build.py waveshare/esp32-s3-touch-lcd-1.69` | see the build note below |
| Touch gestures on hardware | physical board | NOT TESTED |
| IMU thresholds and orientation | physical board | NOT TESTED |
| RTC seed / save-back | physical board | NOT TESTED |
| Battery percentage | physical board + meter | NOT TESTED |
| PIR | not wired | NOT APPLICABLE YET |
| Camera | not selected | NOT APPLICABLE YET |

The host test machine has no host C++ compiler, only the ESP cross toolchain, so
the assertions were executed inside the `espressif/idf` container with gcc 13.
The new test wrapper now probes whether a compiler can build and run a host
binary and skips cleanly when it cannot; several older `test_eye_*` wrappers
still error instead of skipping on this machine, which is a pre-existing issue
outside this slice.

## Hardware validation checklist for the next session

1. Flash, then call `self.sensors.get_status`; expect `sampling_task_running`
   true and `motion_status` / `rtc_status` `ESP_OK`.
2. `self.sensors.get_motion` flat on the desk: Z near +1 g, X/Y near 0. If the
   axes disagree, the posture thresholds in `sensor_interpret.cc` need the real
   orientation, not a rewrite of the detector.
3. Tilt, flip and lift the board while watching the log for `event ...` lines
   from `MhaibotSensorManager`. Expect `posture_changed`, `motion_pickup`,
   `motion_impact`.
4. Stroke the screen bottom-to-top for `touch_pet`, tap three times fast for
   `touch_startle`, single tap for `touch_tap` about 700 ms later.
5. Confirm the face only changes while idle, then repeat during a chat turn and
   confirm it does not.
6. Check `self.sensors.get_rtc_time` after a power cycle with network access, to
   see whether the 90-second save-back held.
7. Measure the battery voltage and compare with `GetBatteryLevel` before trusting
   the 200k/100k divider values.

## Related

- [[MhaiBot-Waveshare-S3-Touch-LCD-1.69-Sensor-Support]] - the first slice this builds on
- [[MhaiBot-Sensor-Integration-Plan]] - PIR/camera pin discipline
- [[MhaiBot-V2-Hardware-Test-Checklist]]
