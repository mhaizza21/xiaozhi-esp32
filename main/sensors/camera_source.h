#ifndef MHAIBOT_CAMERA_SOURCE_H
#define MHAIBOT_CAMERA_SOURCE_H

#include "sensor_types.h"

// Camera integration point for the Mhaibot sensor layer.
//
// NOT IMPLEMENTED YET, on purpose. No camera module is selected for the
// Waveshare ESP32-S3-Touch-LCD-1.69 and no pins are assigned, so wiring a real
// driver here now would only encode a guess.
//
// What is settled is the shape of the integration:
//
//   * Frame capture stays with boards/common/Camera (esp32_camera / esp_video);
//     the sensor layer never owns the frame buffer.
//   * A future MhaibotCameraSource implements MhaibotSensorSource, runs a cheap
//     derived signal on the sampling task (frame-difference activity, or a face
//     present / not present flag), and reports it through the sink -- most
//     likely as OnPresenceSample(), so a camera can substitute for the PIR
//     without the behavior layer knowing which one is fitted.
//   * Anything expensive (a detection model) belongs on its own task and feeds
//     this source through a mailbox, so the sampling task is never blocked.
//
// Checklist before this file grows an implementation:
//   1. Pick the actual camera module and confirm the S3 pin budget against the
//      LCD (SPI), touch/IMU/RTC (I2C) and the extension header.
//   2. Confirm PSRAM headroom for the chosen frame size alongside LVGL.
//   3. Decide whether frames ever leave the device; if so, get that decision
//      recorded before any upload path is written.

#endif  // MHAIBOT_CAMERA_SOURCE_H
