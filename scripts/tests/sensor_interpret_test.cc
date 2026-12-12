// LVGL-free, ESP-IDF-free host test for the Mhaibot sensor interpretation layer.

#include "sensor_interpret.h"

#include <cassert>
#include <cstdio>
#include <string>

namespace {

MhaibotMotionSample MakeSample(float ax, float ay, float az, float gx = 0.0f, float gy = 0.0f,
                               float gz = 0.0f) {
    MhaibotMotionSample sample;
    sample.valid = true;
    sample.accel_g[0] = ax;
    sample.accel_g[1] = ay;
    sample.accel_g[2] = az;
    sample.gyro_dps[0] = gx;
    sample.gyro_dps[1] = gy;
    sample.gyro_dps[2] = gz;
    return sample;
}

void TestInvalidSampleStaysUnavailable() {
    MhaibotMotionSample sample;  // valid == false
    const MhaibotMotionContext context = MhaibotInterpretMotion(sample);
    assert(!context.valid);
    assert(context.posture == "unknown");
    assert(context.primary_event == "unavailable");
}

void TestUprightStillIsStable() {
    const MhaibotMotionContext context = MhaibotInterpretMotion(MakeSample(0.0f, 0.0f, 1.0f));
    assert(context.valid);
    assert(context.posture == "upright");
    assert(context.primary_event == "stable");
    assert(context.suggested_face == "neutral");
    assert(context.stable);
    assert(!context.moving);
}

void TestPostureClassification() {
    assert(MhaibotInterpretMotion(MakeSample(0.0f, 0.0f, -1.0f)).posture == "face_down");
    assert(MhaibotInterpretMotion(MakeSample(1.0f, 0.0f, 0.0f)).posture == "side_or_strong_tilt");
    assert(MhaibotInterpretMotion(MakeSample(0.0f, 0.05f, 0.05f)).posture == "lifted_or_freefall");
}

void TestImpactOverridesEverything() {
    const MhaibotMotionContext context = MhaibotInterpretMotion(MakeSample(0.0f, 0.0f, 2.5f));
    assert(context.impact_like_motion);
    assert(context.primary_event == "impact_like_motion");
    assert(context.suggested_face == "startled");
}

void TestTimeBuckets() {
    assert(std::string(MhaibotTimeBucket(0)) == "night");
    assert(std::string(MhaibotTimeBucket(9)) == "morning");
    assert(std::string(MhaibotTimeBucket(13)) == "afternoon");
    assert(std::string(MhaibotTimeBucket(21)) == "evening");
    assert(std::string(MhaibotTimeBucket(-1)) == "unknown");
    assert(std::string(MhaibotTimeBucket(24)) == "unknown");
}

void TestEventNamesAreStable() {
    assert(std::string(MhaibotSensorEventName(MhaibotSensorEvent::kNone)) == "none");
    assert(std::string(MhaibotSensorEventName(MhaibotSensorEvent::kTouchPet)) == "touch_pet");
    assert(std::string(MhaibotSensorEventName(MhaibotSensorEvent::kMotionImpact)) == "motion_impact");
    assert(std::string(MhaibotSensorEventName(MhaibotSensorEvent::kPresenceCleared)) ==
           "presence_cleared");
}

void TestImpactRespectsCooldown() {
    MhaibotMotionEventDetector detector;
    const MhaibotMotionContext still = MhaibotInterpretMotion(MakeSample(0.0f, 0.0f, 1.0f));
    const MhaibotMotionContext impact = MhaibotInterpretMotion(MakeSample(0.0f, 0.0f, 2.5f));

    // Settle the posture first so the posture-change event does not confuse the
    // cooldown assertions below.
    detector.Update(still, 0);
    detector.Update(still, 500);

    assert(detector.Update(impact, 1000) == MhaibotSensorEvent::kMotionImpact);
    // Still inside the cooldown: the same physical bump must not fire again,
    // and must not be downgraded into a shake either.
    assert(detector.Update(impact, 1500) == MhaibotSensorEvent::kNone);
    assert(detector.Update(impact, 1000 + detector.config().impact_cooldown_ms) ==
           MhaibotSensorEvent::kMotionImpact);
}

void TestPickupBeatsShake() {
    MhaibotMotionEventDetector detector;
    // Free fall with plenty of rotation: both flags are set, pickup must win.
    const MhaibotMotionContext falling =
        MhaibotInterpretMotion(MakeSample(0.0f, 0.05f, 0.05f, 400.0f, 0.0f, 0.0f));
    assert(falling.low_gravity);
    assert(falling.shake_like_motion);
    assert(detector.Update(falling, 500) == MhaibotSensorEvent::kMotionPickup);
}

void TestPostureChangeNeedsHoldTime() {
    MhaibotMotionEventDetector detector;
    const MhaibotMotionContext upright = MhaibotInterpretMotion(MakeSample(0.0f, 0.0f, 1.0f));
    const MhaibotMotionContext face_down = MhaibotInterpretMotion(MakeSample(0.0f, 0.0f, -1.0f));

    // First stable posture is itself a change from "unknown".
    assert(detector.Update(upright, 0) == MhaibotSensorEvent::kNone);
    assert(detector.Update(upright, 500) == MhaibotSensorEvent::kPostureChanged);
    assert(detector.posture() == "upright");

    // A brief flip that does not survive the hold time reports nothing.
    assert(detector.Update(face_down, 600) == MhaibotSensorEvent::kNone);
    assert(detector.Update(upright, 700) == MhaibotSensorEvent::kNone);
    assert(detector.posture() == "upright");

    // Held long enough, it is reported.
    assert(detector.Update(face_down, 1000) == MhaibotSensorEvent::kNone);
    assert(detector.Update(face_down, 1500) == MhaibotSensorEvent::kPostureChanged);
    assert(detector.posture() == "face_down");
}

void TestSettledFiresOnceAfterMotion() {
    MhaibotMotionEventDetector detector;
    const MhaibotMotionContext still = MhaibotInterpretMotion(MakeSample(0.0f, 0.0f, 1.0f));
    const MhaibotMotionContext moving =
        MhaibotInterpretMotion(MakeSample(0.0f, 0.0f, 1.0f, 60.0f, 0.0f, 0.0f));
    assert(moving.moving);

    detector.Update(still, 0);
    detector.Update(still, 500);  // posture change consumed here

    detector.Update(moving, 1000);
    assert(detector.Update(still, 1100) == MhaibotSensorEvent::kNone);
    assert(detector.Update(still, 1100 + detector.config().settle_delay_ms) ==
           MhaibotSensorEvent::kMotionSettled);
    // Only once per motion burst.
    assert(detector.Update(still, 5000) == MhaibotSensorEvent::kNone);
}

void TestPresenceDebouncerIgnoresShortSpike() {
    MhaibotPresenceDebouncer debouncer;
    assert(debouncer.Update(false, 0) == MhaibotSensorEvent::kNone);
    // High for less than confirm_ms, then low again.
    assert(debouncer.Update(true, 100) == MhaibotSensorEvent::kNone);
    assert(debouncer.Update(false, 150) == MhaibotSensorEvent::kNone);
    assert(!debouncer.present());
}

void TestPresenceDebouncerLatchesAndClears() {
    MhaibotPresenceDebouncer debouncer;
    debouncer.Update(false, 0);
    debouncer.Update(true, 1000);
    assert(debouncer.Update(true, 1300) == MhaibotSensorEvent::kPresenceDetected);
    assert(debouncer.present());

    // A gap between PIR retriggers must not clear presence immediately.
    debouncer.Update(false, 1400);
    assert(debouncer.Update(false, 2000) == MhaibotSensorEvent::kNone);
    assert(debouncer.present());

    assert(debouncer.Update(false, 1400 + 3000) == MhaibotSensorEvent::kPresenceCleared);
    assert(!debouncer.present());
}

void TestPresenceDebouncerHonoursActiveLowConfig() {
    MhaibotPresenceDebouncer::Config config;
    config.confirm_ms = 50;
    config.clear_ms = 100;
    MhaibotPresenceDebouncer debouncer(config);

    debouncer.Update(false, 0);
    debouncer.Update(true, 10);
    assert(debouncer.Update(true, 70) == MhaibotSensorEvent::kPresenceDetected);
    debouncer.Update(false, 80);
    assert(debouncer.Update(false, 200) == MhaibotSensorEvent::kPresenceCleared);
}

}  // namespace

int main() {
    TestInvalidSampleStaysUnavailable();
    TestUprightStillIsStable();
    TestPostureClassification();
    TestImpactOverridesEverything();
    TestTimeBuckets();
    TestEventNamesAreStable();
    TestImpactRespectsCooldown();
    TestPickupBeatsShake();
    TestPostureChangeNeedsHoldTime();
    TestSettledFiresOnceAfterMotion();
    TestPresenceDebouncerIgnoresShortSpike();
    TestPresenceDebouncerLatchesAndClears();
    TestPresenceDebouncerHonoursActiveLowConfig();
    std::printf("sensor_interpret_test: all assertions passed\n");
    return 0;
}
