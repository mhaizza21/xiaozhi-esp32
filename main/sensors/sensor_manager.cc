#include "sensor_manager.h"

#include <esp_log.h>
#include <esp_timer.h>

#define TAG "MhaibotSensorManager"

namespace {
uint32_t NowMs() {
    return static_cast<uint32_t>(esp_timer_get_time() / 1000);
}
}  // namespace

MhaibotSensorManager::MhaibotSensorManager() {
    mutex_ = xSemaphoreCreateMutex();
}

MhaibotSensorManager::~MhaibotSensorManager() {
    Stop();
    if (mutex_ != nullptr) {
        vSemaphoreDelete(mutex_);
        mutex_ = nullptr;
    }
}

void MhaibotSensorManager::AddSource(MhaibotSensorSource* source) {
    if (source == nullptr) {
        return;
    }
    if (task_ != nullptr) {
        ESP_LOGW(TAG, "ignoring source %s added after Start()", source->name());
        return;
    }
    sources_.push_back(SourceSlot{source, 0});
}

void MhaibotSensorManager::AddListener(MhaibotSensorEventHandler handler) {
    if (!handler) {
        return;
    }
    if (task_ != nullptr) {
        ESP_LOGW(TAG, "ignoring listener added after Start()");
        return;
    }
    listeners_.push_back(std::move(handler));
}

void MhaibotSensorManager::Start(uint32_t tick_ms, uint32_t stack_size, UBaseType_t priority) {
    if (task_ != nullptr) {
        return;
    }
    if (sources_.empty()) {
        ESP_LOGW(TAG, "no sensor sources registered; sampling task not started");
        return;
    }

    tick_ms_ = tick_ms > 0 ? tick_ms : 20;
    stop_requested_ = false;
    task_running_ = true;
    BaseType_t created = xTaskCreate(&MhaibotSensorManager::TaskEntry, "mhai_sensors", stack_size,
                                     this, priority, &task_);
    if (created != pdPASS) {
        task_ = nullptr;
        task_running_ = false;
        ESP_LOGE(TAG, "sampling task creation failed");
        return;
    }
    ESP_LOGI(TAG, "sampling task started: %d sources, tick %ums",
             static_cast<int>(sources_.size()), static_cast<unsigned>(tick_ms_));
}

void MhaibotSensorManager::Stop() {
    if (task_ == nullptr) {
        return;
    }
    stop_requested_ = true;
    // The task deletes itself once it observes the flag.
    while (task_running_) {
        vTaskDelay(pdMS_TO_TICKS(tick_ms_));
    }
    task_ = nullptr;
}

void MhaibotSensorManager::TaskEntry(void* arg) {
    static_cast<MhaibotSensorManager*>(arg)->TaskLoop();
}

void MhaibotSensorManager::TaskLoop() {
    TickType_t last_wake = xTaskGetTickCount();
    while (!stop_requested_) {
        const uint32_t now_ms = NowMs();
        for (auto& slot : sources_) {
            if (slot.source == nullptr || !slot.source->available()) {
                continue;
            }
            if (now_ms < slot.next_poll_ms) {
                continue;
            }
            slot.source->Poll(now_ms, *this);
            const uint32_t interval = slot.source->poll_interval_ms();
            slot.next_poll_ms = now_ms + (interval > 0 ? interval : tick_ms_);
        }
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(tick_ms_));
    }

    task_running_ = false;
    vTaskDelete(nullptr);
}

void MhaibotSensorManager::OnMotionSample(const MhaibotMotionSample& sample, uint32_t now_ms) {
    const MhaibotMotionContext context = MhaibotInterpretMotion(sample);

    if (xSemaphoreTake(mutex_, portMAX_DELAY) == pdTRUE) {
        snapshot_.timestamp_ms = now_ms;
        snapshot_.motion_sample = sample;
        snapshot_.motion_context = context;
        xSemaphoreGive(mutex_);
    }

    const MhaibotSensorEvent event = motion_detector_.Update(context, now_ms);
    if (event != MhaibotSensorEvent::kNone) {
        Dispatch(event, "imu", now_ms);
    }
}

void MhaibotSensorManager::OnRtcTime(const MhaibotRtcTime& time, uint32_t now_ms) {
    if (xSemaphoreTake(mutex_, portMAX_DELAY) == pdTRUE) {
        snapshot_.timestamp_ms = now_ms;
        snapshot_.rtc_time = time;
        xSemaphoreGive(mutex_);
    }
}

void MhaibotSensorManager::OnTouchSample(const MhaibotTouchSample& sample, uint32_t now_ms) {
    if (xSemaphoreTake(mutex_, portMAX_DELAY) == pdTRUE) {
        snapshot_.timestamp_ms = now_ms;
        snapshot_.touch_sample = sample;
        xSemaphoreGive(mutex_);
    }
}

void MhaibotSensorManager::OnPresenceSample(const MhaibotPresenceSample& sample, uint32_t now_ms) {
    if (xSemaphoreTake(mutex_, portMAX_DELAY) == pdTRUE) {
        snapshot_.timestamp_ms = now_ms;
        snapshot_.presence = sample;
        xSemaphoreGive(mutex_);
    }
}

void MhaibotSensorManager::OnEvent(MhaibotSensorEvent event, const char* source, uint32_t now_ms) {
    if (event == MhaibotSensorEvent::kNone) {
        return;
    }
    Dispatch(event, source != nullptr ? source : "unknown", now_ms);
}

void MhaibotSensorManager::Dispatch(MhaibotSensorEvent event, const char* source, uint32_t now_ms) {
    MhaibotSensorEventInfo info;
    info.event = event;
    info.timestamp_ms = now_ms;
    info.source = source;

    if (xSemaphoreTake(mutex_, portMAX_DELAY) == pdTRUE) {
        info.posture = snapshot_.motion_context.posture;
        snapshot_.last_event = event;
        snapshot_.event_count++;
        if (event == MhaibotSensorEvent::kTouchTap || event == MhaibotSensorEvent::kTouchPet ||
            event == MhaibotSensorEvent::kTouchStartle) {
            snapshot_.last_touch_event_ms = now_ms;
        }
        xSemaphoreGive(mutex_);
    }

    ESP_LOGI(TAG, "event %s from %s (posture %s)", MhaibotSensorEventName(event), info.source.c_str(),
             info.posture.c_str());

    for (auto& listener : listeners_) {
        listener(info);
    }
}

MhaibotSensorSnapshot MhaibotSensorManager::GetSnapshot() {
    MhaibotSensorSnapshot copy;
    if (xSemaphoreTake(mutex_, portMAX_DELAY) == pdTRUE) {
        copy = snapshot_;
        xSemaphoreGive(mutex_);
    }
    return copy;
}
