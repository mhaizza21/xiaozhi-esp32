# Waveshare ESP32-S3-Touch-LCD-1.69

Board support for the Waveshare ESP32-S3-Touch-LCD-1.69 Mhaibot sensor path.

## Hardware Profile

| Function | Device | Interface | GPIO / Address |
|---|---|---|---|
| LCD | ST7789V2 240x280 | SPI | DC GPIO4, CS GPIO5, CLK GPIO6, DIN GPIO7, RST GPIO8, BL GPIO15 |
| Touch | CST816T | I2C | address 0x15, SCL GPIO10, SDA GPIO11, RST GPIO13, INT GPIO14 |
| IMU | QMI8658C | I2C | address 0x6B, INT1 GPIO38 (not used yet, polled instead) |
| RTC | PCF85063ATL | I2C | address 0x51, INT GPIO39 (not used yet, polled instead) |
| Buzzer | onboard buzzer | GPIO / PWM | GPIO42 (not driven by firmware yet) |
| Battery ADC | voltage divider | ADC1 CH0 | GPIO1, VBAT = VADC x 3 |
| Power hold | SYS_EN | GPIO | GPIO41 |
| Power button state | SYS_OUT | GPIO | GPIO40 (not read yet) |
| PIR | not fitted | GPIO | no pin assigned; see below |
| Camera | not selected | - | integration point only; see `main/sensors/camera_source.h` |

## Software Architecture

The sensor code is split so that each layer can be changed, or tested, on its own:

```
main/sensors/
  sensor_types.h             value types + SensorSource / SensorSink interfaces (no ESP-IDF)
  sensor_interpret.{h,cc}    posture + motion classification, event detectors (no ESP-IDF, host tested)
  sensor_manager.{h,cc}      the single sampling task, snapshot, event dispatch
  i2c_register_device.{h,cc} non-aborting register I2C helper for optional chips
  drivers/qmi8658.{h,cc}     IMU driver
  drivers/pcf85063.{h,cc}    RTC driver, including system-clock seeding
  drivers/pir_sensor.{h,cc}  generic digital presence sensor, opt-in by GPIO
  camera_source.h            camera integration point, deliberately unimplemented
  mhaibot_sensor_hub.{h,cc}  board-facing facade + MCP diagnostic JSON

main/boards/waveshare/esp32-s3-touch-lcd-1.69/
  mhaibot_touch_source.{h,cc}  CST816T as a sensor source, read through LVGL
  mhaibot_interaction_model.*  pet / startle gesture detectors
```

One FreeRTOS task (`mhai_sensors`) polls every registered source at that source's
own interval: IMU 20 Hz, touch 50 Hz, RTC every 30 s, PIR 10 Hz. Interpreted
state lives in one snapshot behind a mutex; discrete events are pushed to
listeners registered before the task starts.

Adding a sensor later means implementing `MhaibotSensorSource` and calling
`MhaibotSensorHub::AddSource()`. No existing source, and no MCP caller, has to
change.

### Touch is read through LVGL, not the chip

`esp_lvgl_port` owns the `esp_lcd_touch` handle and reads it from the LVGL task.
Opening a second I2C device on the CST816T would race with that, so
`MhaiBotTouchSource` reads the LVGL input device under the LVGL port lock and
only classifies the resulting points.

### Sensor events

| Event | Meaning | Face while idle |
|---|---|---|
| `touch_tap` | short press, held back until the startle window passes | happy |
| `touch_pet` | stroke across the pet zone | happy |
| `touch_startle` | three quick taps in one spot | surprised |
| `motion_impact` | acceleration above 1.8 g | surprised |
| `motion_shake` | rotation above 180 dps without an impact | confused |
| `motion_pickup` | near free fall | surprised |
| `motion_settled` | still again after a motion burst | neutral |
| `posture_changed` | new posture held for 400 ms | confused when face down, else neutral |
| `presence_detected` / `presence_cleared` | debounced PIR | happy on detect |

Events change the face only while the device state is idle: a chat turn owns the
display and is never interrupted by a bump on the desk.

## Build

```sh
python scripts/build.py waveshare/esp32-s3-touch-lcd-1.69 --name esp32-s3-touch-lcd-1.69
```

Host unit tests for the interpretation layer (no ESP-IDF needed, skipped when the
machine has no host C++ compiler):

```sh
python -m unittest scripts.tests.test_sensor_interpret
```

## Diagnostic Tools

| Tool | Purpose |
|---|---|
| `self.sensors.get_status` | Board-level status for touch, IMU, RTC, sampling task, PIR/camera state |
| `self.sensors.get_motion` | One QMI8658 accelerometer/gyroscope sample |
| `self.sensors.get_rtc_time` | PCF85063 time registers and clock integrity flag |
| `self.sensors.get_touch_last_event` | CST816T bring-up state, last gesture, and current touch point |
| `self.sensors.sync_rtc_from_system` | Write the system clock into the RTC |
| `self.sensors.get_interaction_context` | Posture, motion event, touch freshness, time bucket, presence, last event |

## Clock Behaviour

At boot the RTC seeds the system clock, but only when the oscillator-stop flag is
clear and the stored year is 2024 or later. Ninety seconds after boot the
firmware writes the system clock back to the RTC, so a device that reached the
network keeps a good time across power cycles. `self.sensors.sync_rtc_from_system`
does the same on demand.

## PIR and Camera

Both are built but inert:

* PIR: define `MHAIBOT_PIR_GPIO` in `config.h` to enable it. Nothing is driven
  until then. Do not pick a pin before checking the module against the extension
  header and the pins already used by LCD, touch and I2C.
* Camera: `main/sensors/camera_source.h` records the intended shape (frame capture
  stays with `boards/common/Camera`, the source reports a derived signal through
  the existing presence field) and the checklist to work through before writing it.

## Validation Boundary

A successful build proves only that the firmware compiles for this board profile,
and the host unit tests prove only that the interpretation logic behaves as
specified against synthetic samples.

Everything physical is `NOT TESTED` until it has been exercised on the real
board: LCD, touch, gesture thresholds, IMU orientation and thresholds, RTC,
battery ADC scaling, power behaviour, buzzer, PIR and camera.
