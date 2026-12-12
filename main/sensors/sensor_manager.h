#ifndef MHAIBOT_SENSOR_MANAGER_H
#define MHAIBOT_SENSOR_MANAGER_H

#include "sensor_interpret.h"
#include "sensor_types.h"

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <functional>
#include <vector>

// Everything the behavior layer is allowed to look at, as of the last sampling
// tick. Copied out under the manager lock so callers never touch live state.
struct MhaibotSensorSnapshot {
    uint32_t timestamp_ms = 0;
    MhaibotMotionSample motion_sample;
    MhaibotMotionContext motion_context;
    MhaibotRtcTime rtc_time;
    MhaibotTouchSample touch_sample;
    MhaibotPresenceSample presence;
    uint32_t last_touch_event_ms = 0;
    uint32_t event_count = 0;
    MhaibotSensorEvent last_event = MhaibotSensorEvent::kNone;
};

using MhaibotSensorEventHandler = std::function<void(const MhaibotSensorEventInfo&)>;

// Owns the single sampling task for the board.
//
// Sources are registered before Start() and polled at their own requested
// interval. Interpreted state is kept in one snapshot behind a mutex, and
// discrete events are pushed to registered listeners from the sampling task.
//
// Listeners run on the sampling task, so they must be cheap and must not block.
// Anything that touches the UI or the application state machine should hop
// through Application::Schedule().
class MhaibotSensorManager : public MhaibotSensorSink {
public:
    MhaibotSensorManager();
    ~MhaibotSensorManager() override;

    MhaibotSensorManager(const MhaibotSensorManager&) = delete;
    MhaibotSensorManager& operator=(const MhaibotSensorManager&) = delete;

    // Ownership stays with the caller; sources must outlive the manager.
    // Both must be registered before Start(); the sampling task reads these
    // lists without a lock, so growing them afterwards is refused.
    void AddSource(MhaibotSensorSource* source);
    void AddListener(MhaibotSensorEventHandler handler);

    // Starts the sampling task. Safe to call once; later calls are ignored.
    void Start(uint32_t tick_ms = 20, uint32_t stack_size = 4096,
               UBaseType_t priority = tskIDLE_PRIORITY + 2);
    void Stop();

    MhaibotSensorSnapshot GetSnapshot();
    bool running() const { return task_running_; }

    // MhaibotSensorSink -- called by sources from the sampling task.
    void OnMotionSample(const MhaibotMotionSample& sample, uint32_t now_ms) override;
    void OnRtcTime(const MhaibotRtcTime& time, uint32_t now_ms) override;
    void OnTouchSample(const MhaibotTouchSample& sample, uint32_t now_ms) override;
    void OnPresenceSample(const MhaibotPresenceSample& sample, uint32_t now_ms) override;
    void OnEvent(MhaibotSensorEvent event, const char* source, uint32_t now_ms) override;

private:
    struct SourceSlot {
        MhaibotSensorSource* source = nullptr;
        uint32_t next_poll_ms = 0;
    };

    static void TaskEntry(void* arg);
    void TaskLoop();
    void Dispatch(MhaibotSensorEvent event, const char* source, uint32_t now_ms);

    std::vector<SourceSlot> sources_;
    std::vector<MhaibotSensorEventHandler> listeners_;
    MhaibotSensorSnapshot snapshot_;
    MhaibotMotionEventDetector motion_detector_;
    SemaphoreHandle_t mutex_ = nullptr;
    TaskHandle_t task_ = nullptr;
    uint32_t tick_ms_ = 20;
    volatile bool stop_requested_ = false;
    volatile bool task_running_ = false;
};

#endif  // MHAIBOT_SENSOR_MANAGER_H
