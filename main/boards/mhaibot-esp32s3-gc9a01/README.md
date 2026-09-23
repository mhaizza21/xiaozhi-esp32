# MhaiBot ESP32-S3 GC9A01

Display-first board support for an ESP32-S3 N16R8 module and a 240x240 GC9A01 panel.

## Display wiring

| GC9A01 | ESP32-S3 |
| --- | --- |
| CS | GPIO8 |
| DC | GPIO9 |
| RST | GPIO10 |
| MOSI / SDA | GPIO11 |
| SCLK / SCL | GPIO12 |
| GND | GND |

Keep the panel VCC and backlight wiring identical to the standalone GC9A01 test that was already verified on this hardware. The firmware does not control a separate backlight GPIO yet.

## Build

```powershell
python scripts/build.py mhaibot-esp32s3-gc9a01 --name mhaibot-esp32s3-gc9a01
```

## INMP441 microphone wiring

| INMP441 | ESP32-S3 |
| --- | --- |
| VDD | 3V3 |
| GND | GND |
| SCK | GPIO5 |
| WS | GPIO6 |
| SD | GPIO7 |
| L/R | GND (left channel) |

The current stage initializes the boot button, display, and INMP441 microphone. Speaker output remains disabled until the MAX98357A fault is isolated. Touch, battery monitoring, and display power-save behavior are also deferred.

Before flashing, verify the exact ESP32-S3 board, serial port, panel voltage, common ground, and all five display signal wires.
