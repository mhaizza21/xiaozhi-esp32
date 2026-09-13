#include "application.h"
#include "button.h"
#include "codecs/no_audio_codec.h"
#include "config.h"
#include "display/lcd_display.h"
#include "mcp_server.h"
#include "mhaibot_behavior_model.h"
#include "mhaibot_face_v2.h"
#include "mhaibot_sensor_hub.h"
#include "wifi_board.h"

#include <driver/gpio.h>
#include <driver/i2c_master.h>
#include <driver/spi_master.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_vendor.h>
#include <esp_lcd_touch_cst816s.h>
#include <esp_log.h>
#include <esp_lvgl_port.h>
#include <freertos/task.h>
#include <lvgl.h>

#include <atomic>
#include <algorithm>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#define TAG "WsS3TouchLcd169"

namespace {
lv_color_t MhaiBotFaceColor() {
    return lv_color_hex(0x00E5FF);
}

class MhaiBotLcdDisplay : public SpiLcdDisplay {
public:
    MhaiBotLcdDisplay(esp_lcd_panel_io_handle_t panel_io, esp_lcd_panel_handle_t panel,
                      int width, int height, int offset_x, int offset_y, bool mirror_x,
                      bool mirror_y, bool swap_xy)
        : SpiLcdDisplay(panel_io, panel, width, height, offset_x, offset_y, mirror_x,
                        mirror_y, swap_xy) {}

    ~MhaiBotLcdDisplay() override {
        DisplayLockGuard lock(this);
        face_.reset();
    }

    void SetupUI() override {
        SpiLcdDisplay::SetupUI();

        DisplayLockGuard lock(this);
        ApplyMhaiBotFaceTheme();
        CreateMhaiBotFace();
        ShowMhaiBotFace("neutral");
        ESP_LOGI(TAG, "MhaiBot FaceV2 registered as primary display emotion layer");
    }

    void SetEmotion(const char* emotion) override {
        if (face_ == nullptr) {
            SpiLcdDisplay::SetEmotion(emotion);
            return;
        }

        DisplayLockGuard lock(this);
        ShowMhaiBotFace(emotion);
    }

    void SetTheme(Theme* theme) override {
        SpiLcdDisplay::SetTheme(theme);
        if (face_ == nullptr) {
            return;
        }

        DisplayLockGuard lock(this);
        ApplyMhaiBotFaceTheme();
        face_->SetColor(MhaiBotFaceColor());
    }

    void SetStatus(const char* status) override {
        DisplayLockGuard lock(this);
        ApplyMhaiBotFaceTheme();
        ApplyFaceVisibility();
    }

    void ShowNotification(const std::string& notification, int duration_ms) override {
        ShowNotification(notification.c_str(), duration_ms);
    }

    void ShowNotification(const char* notification, int duration_ms) override {
        (void)notification;
        (void)duration_ms;

        DisplayLockGuard lock(this);
        if (face_ != nullptr) {
            face_->SetEmotion(MhaiBotFaceV2::Emotion::kHappy);
            PublishBehaviorIntentLocked("notification");
        }
        ApplyMhaiBotFaceTheme();
        ApplyFaceVisibility();
    }

    void SetChatMessage(const char* role, const char* content) override {
        (void)role;
        (void)content;

        DisplayLockGuard lock(this);
        ApplyMhaiBotFaceTheme();
        ApplyFaceVisibility();
    }

    void ClearChatMessages() override {
        DisplayLockGuard lock(this);
        ApplyMhaiBotFaceTheme();
        ApplyFaceVisibility();
    }

    void UpdateStatusBar(bool update_all) override {
        (void)update_all;

        DisplayLockGuard lock(this);
        ApplyMhaiBotFaceTheme();
        ApplyFaceVisibility();
    }

private:
    void ApplyMhaiBotFaceTheme() {
        lv_obj_t* screen = lv_screen_active();
        lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
        lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);

        lv_obj_t* dark_surfaces[] = {container_, content_};
        for (auto* obj : dark_surfaces) {
            if (obj == nullptr) {
                continue;
            }
            lv_obj_set_style_bg_color(obj, lv_color_black(), 0);
            lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
            lv_obj_set_style_border_width(obj, 0, 0);
        }

        lv_obj_t* hidden_chrome[] = {
            top_bar_,           status_bar_,         bottom_bar_,
            low_battery_popup_, notification_label_, chat_message_label_,
            network_label_,     mute_label_,         battery_label_,
            status_label_,
        };
        for (auto* obj : hidden_chrome) {
            if (obj != nullptr) {
                lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
            }
        }
    }

    void CreateMhaiBotFace() {
        if (face_ != nullptr || container_ == nullptr) {
            return;
        }

        MhaiBotFaceV2::Config config{};
        config.root_width = DISPLAY_WIDTH;
        config.root_height = DISPLAY_HEIGHT;
        config.vertical_offset = 0;
        config.eye_width = 46;
        config.eye_height = 46;
        config.eye_gap = 34;
        config.eye_y = 88;
        config.corner_radius = 14;
        config.tick_ms = 33;
        config.transition_ms = 260;

        face_ = std::make_unique<MhaiBotFaceV2>(lv_screen_active(), MhaiBotFaceColor(), config);
        face_->SetColor(MhaiBotFaceColor());
    }

    static MhaiBotFaceV2::Emotion MapEmotion(const char* emotion) {
        if (emotion == nullptr) {
            return MhaiBotFaceV2::Emotion::kNeutral;
        }
        if (std::strcmp(emotion, "robot_2") == 0) {
            return MhaiBotFaceV2::Emotion::kRobot2;
        }
        if (std::strcmp(emotion, "happy") == 0 || std::strcmp(emotion, "laughing") == 0 ||
            std::strcmp(emotion, "funny") == 0 || std::strcmp(emotion, "notification") == 0 ||
            std::strcmp(emotion, "excited") == 0) {
            return MhaiBotFaceV2::Emotion::kHappy;
        }
        if (std::strcmp(emotion, "thinking") == 0 || std::strcmp(emotion, "confused") == 0 ||
            std::strcmp(emotion, "warning") == 0) {
            return MhaiBotFaceV2::Emotion::kThinking;
        }
        if (std::strcmp(emotion, "listening") == 0 || std::strcmp(emotion, "surprised") == 0 ||
            std::strcmp(emotion, "shocked") == 0) {
            return MhaiBotFaceV2::Emotion::kListening;
        }
        if (std::strcmp(emotion, "speaking") == 0) {
            return MhaiBotFaceV2::Emotion::kSpeaking;
        }
        if (std::strcmp(emotion, "relaxed") == 0) {
            return MhaiBotFaceV2::Emotion::kRelaxed;
        }
        if (std::strcmp(emotion, "confident") == 0) {
            return MhaiBotFaceV2::Emotion::kConfident;
        }
        if (std::strcmp(emotion, "sleepy") == 0) {
            return MhaiBotFaceV2::Emotion::kSleepy;
        }
        if (std::strcmp(emotion, "sleeping") == 0 || std::strcmp(emotion, "sleep") == 0) {
            return MhaiBotFaceV2::Emotion::kSleeping;
        }
        return MhaiBotFaceV2::Emotion::kNeutral;
    }

    void ShowMhaiBotFace(const char* emotion) {
        if (gif_controller_) {
            gif_controller_->Stop();
            gif_controller_.reset();
        }
        if (emoji_box_ != nullptr) {
            lv_obj_add_flag(emoji_box_, LV_OBJ_FLAG_HIDDEN);
        }
        if (emoji_label_ != nullptr) {
            lv_obj_add_flag(emoji_label_, LV_OBJ_FLAG_HIDDEN);
        }
        if (emoji_image_ != nullptr) {
            lv_obj_add_flag(emoji_image_, LV_OBJ_FLAG_HIDDEN);
        }
        if (face_ == nullptr) {
            return;
        }
        face_->SetColor(MhaiBotFaceColor());
        face_->SetEmotion(MapEmotion(emotion));
        PublishBehaviorIntentLocked(emotion);
        ApplyFaceVisibility();
    }

    void ApplyFaceVisibility() {
        if (face_ == nullptr) {
            return;
        }
        face_->Show();
    }

    void PublishBehaviorIntentLocked(const char* emotion) {
        if (face_ == nullptr) {
            return;
        }

        MhaiBotBehaviorInput input{};
        input.state = Application::GetInstance().GetDeviceState();
        input.emotion = emotion;
        input.groggy_wake_active = face_->IsGroggyWakeActive();
        input.servo_available = false;

        face_->PublishIntent(behavior_model_.FromInput(input).eye);
    }

    std::unique_ptr<MhaiBotFaceV2> face_;
    MhaiBotBehaviorModel behavior_model_;
};
}  // namespace

class WaveshareEsp32s3TouchLcd169 : public WifiBoard {
private:
    i2c_master_bus_handle_t i2c_bus_ = nullptr;
    LcdDisplay* display_ = nullptr;
    MhaibotSensorHub* sensor_hub_ = nullptr;
    Button boot_button_;
#if MHAIBOT_AUDIO_LOOPBACK_DIAGNOSTIC
    std::atomic<bool> audio_loopback_running_{false};
#endif

    void InitializePowerControl() {
        gpio_config_t hold_cfg = {};
        hold_cfg.pin_bit_mask = 1ULL << PWR_HOLD_GPIO;
        hold_cfg.mode = GPIO_MODE_OUTPUT;
        ESP_ERROR_CHECK(gpio_config(&hold_cfg));
        gpio_set_level(PWR_HOLD_GPIO, 1);
    }

    void InitializeI2c() {
        i2c_master_bus_config_t i2c_bus_cfg = {};
        i2c_bus_cfg.i2c_port = I2C_PORT;
        i2c_bus_cfg.sda_io_num = I2C_SDA_IO;
        i2c_bus_cfg.scl_io_num = I2C_SCL_IO;
        i2c_bus_cfg.clk_source = I2C_CLK_SRC_DEFAULT;
        i2c_bus_cfg.glitch_ignore_cnt = 7;
        i2c_bus_cfg.flags.enable_internal_pullup = 1;
        ESP_ERROR_CHECK(i2c_new_master_bus(&i2c_bus_cfg, &i2c_bus_));
    }

    void InitializeSensors() {
        sensor_hub_ = new MhaibotSensorHub(i2c_bus_);
        sensor_hub_->InitializeMotion();
        sensor_hub_->InitializeRtc();
    }

    void InitializeSpi() {
        spi_bus_config_t buscfg = {};
        buscfg.mosi_io_num = DISPLAY_MOSI_PIN;
        buscfg.miso_io_num = GPIO_NUM_NC;
        buscfg.sclk_io_num = DISPLAY_CLK_PIN;
        buscfg.quadwp_io_num = GPIO_NUM_NC;
        buscfg.quadhd_io_num = GPIO_NUM_NC;
        buscfg.max_transfer_sz = DISPLAY_WIDTH * DISPLAY_HEIGHT * sizeof(uint16_t);
        ESP_ERROR_CHECK(spi_bus_initialize(DISPLAY_SPI_HOST, &buscfg, SPI_DMA_CH_AUTO));
    }

    void InitializeDisplay() {
        esp_lcd_panel_io_handle_t panel_io = nullptr;
        esp_lcd_panel_handle_t panel = nullptr;

        ESP_LOGI(TAG, "Install ST7789 panel IO");
        esp_lcd_panel_io_spi_config_t io_config = {};
        io_config.cs_gpio_num = DISPLAY_CS_PIN;
        io_config.dc_gpio_num = DISPLAY_DC_PIN;
        io_config.spi_mode = 0;
        io_config.pclk_hz = 40 * 1000 * 1000;
        io_config.trans_queue_depth = 10;
        io_config.lcd_cmd_bits = 8;
        io_config.lcd_param_bits = 8;
        ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)DISPLAY_SPI_HOST, &io_config, &panel_io));

        ESP_LOGI(TAG, "Install ST7789 panel driver");
        esp_lcd_panel_dev_config_t panel_config = {};
        panel_config.reset_gpio_num = DISPLAY_RST_PIN;
        panel_config.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
        panel_config.bits_per_pixel = 16;
        ESP_ERROR_CHECK(esp_lcd_new_panel_st7789(panel_io, &panel_config, &panel));
        ESP_ERROR_CHECK(esp_lcd_panel_reset(panel));
        ESP_ERROR_CHECK(esp_lcd_panel_init(panel));
        ESP_ERROR_CHECK(esp_lcd_panel_invert_color(panel, DISPLAY_INVERT_COLOR));
        ESP_ERROR_CHECK(esp_lcd_panel_swap_xy(panel, DISPLAY_SWAP_XY));
        ESP_ERROR_CHECK(esp_lcd_panel_mirror(panel, DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y));
        ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel, true));

        display_ = new MhaiBotLcdDisplay(panel_io, panel, DISPLAY_WIDTH, DISPLAY_HEIGHT, DISPLAY_OFFSET_X,
                                         DISPLAY_OFFSET_Y, DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y, DISPLAY_SWAP_XY);
    }

    void InitializeTouch() {
        gpio_config_t reset_cfg = {};
        reset_cfg.pin_bit_mask = 1ULL << TOUCH_RST_PIN;
        reset_cfg.mode = GPIO_MODE_OUTPUT;
        ESP_ERROR_CHECK(gpio_config(&reset_cfg));
        gpio_set_level(TOUCH_RST_PIN, 0);
        vTaskDelay(pdMS_TO_TICKS(20));
        gpio_set_level(TOUCH_RST_PIN, 1);
        vTaskDelay(pdMS_TO_TICKS(100));

        esp_lcd_touch_handle_t tp = nullptr;
        esp_lcd_touch_config_t tp_cfg = {
            .x_max = DISPLAY_WIDTH - 1,
            .y_max = DISPLAY_HEIGHT - 1,
            .rst_gpio_num = GPIO_NUM_NC,
            .int_gpio_num = TOUCH_INT_PIN,
            .levels = {
                .reset = 0,
                .interrupt = 0,
            },
            .flags = {
                .swap_xy = 0,
                .mirror_x = 0,
                .mirror_y = 0,
            },
        };

        esp_lcd_panel_io_handle_t tp_io_handle = nullptr;
        esp_lcd_panel_io_i2c_config_t tp_io_config = {};
        tp_io_config.dev_addr = ESP_LCD_TOUCH_IO_I2C_CST816S_ADDRESS;
        tp_io_config.control_phase_bytes = 1;
        tp_io_config.lcd_cmd_bits = 8;
        tp_io_config.lcd_param_bits = 0;
        tp_io_config.flags.disable_control_phase = 1;
        tp_io_config.scl_speed_hz = 400 * 1000;
        ESP_ERROR_CHECK(esp_lcd_new_panel_io_i2c(i2c_bus_, &tp_io_config, &tp_io_handle));
        ESP_ERROR_CHECK(esp_lcd_touch_new_i2c_cst816s(tp_io_handle, &tp_cfg, &tp));

        lvgl_port_touch_cfg_t touch_cfg = {};
        touch_cfg.disp = lv_display_get_default();
        touch_cfg.handle = tp;
        lvgl_port_add_touch(&touch_cfg);
        if (sensor_hub_) {
            sensor_hub_->SetTouchInitialized(true);
        }
        ESP_LOGI(TAG, "CST816T touch registered with LVGL");
    }

    void InitializeButtons() {
        boot_button_.OnClick([this]() {
            auto& app = Application::GetInstance();
            if (sensor_hub_) {
                sensor_hub_->RecordTouchEvent("boot_button_click");
            }
#if MHAIBOT_AUDIO_LOOPBACK_DIAGNOSTIC
            StartMicOnlyDiagnostic();
            return;
#endif
            if (app.GetDeviceState() == kDeviceStateStarting) {
                EnterWifiConfigMode();
                return;
            }
            app.ToggleChatState();
        });
    }

#if MHAIBOT_AUDIO_LOOPBACK_DIAGNOSTIC
    static void SpeakerBeepDiagnosticTaskEntry(void* arg) {
        static_cast<WaveshareEsp32s3TouchLcd169*>(arg)->SpeakerBeepDiagnosticTask();
    }

    static void AutoSpeakerBeepDiagnosticTaskEntry(void* arg) {
        auto* board = static_cast<WaveshareEsp32s3TouchLcd169*>(arg);
        vTaskDelay(pdMS_TO_TICKS(8000));
        ESP_LOGI(TAG, "MHAIBOT_SPEAKER_BEEP_AUTO_TRIGGER");
        board->StartSpeakerBeepDiagnostic();
        vTaskDelete(nullptr);
    }

    static void MicOnlyDiagnosticTaskEntry(void* arg) {
        static_cast<WaveshareEsp32s3TouchLcd169*>(arg)->MicOnlyDiagnosticTask();
    }

    static void AutoMicOnlyDiagnosticTaskEntry(void* arg) {
        auto* board = static_cast<WaveshareEsp32s3TouchLcd169*>(arg);
        vTaskDelay(pdMS_TO_TICKS(8000));
        ESP_LOGI(TAG, "MHAIBOT_MIC_ONLY_AUTO_TRIGGER");
        board->StartMicOnlyDiagnostic();
        vTaskDelete(nullptr);
    }

    static void AudioLoopbackDiagnosticTaskEntry(void* arg) {
        static_cast<WaveshareEsp32s3TouchLcd169*>(arg)->AudioLoopbackDiagnosticTask();
    }

    void StartAutoSpeakerBeepDiagnostic() {
        BaseType_t created = xTaskCreate(&AutoSpeakerBeepDiagnosticTaskEntry, "mhai_spk_auto",
            3072, this, tskIDLE_PRIORITY + 1, nullptr);
        if (created != pdPASS) {
            ESP_LOGE(TAG, "MHAIBOT_SPEAKER_BEEP_AUTO_TASK_CREATE_FAILED");
        }
    }

    void StartAutoMicOnlyDiagnostic() {
        BaseType_t created = xTaskCreate(&AutoMicOnlyDiagnosticTaskEntry, "mhai_mic_auto",
            3072, this, tskIDLE_PRIORITY + 1, nullptr);
        if (created != pdPASS) {
            ESP_LOGE(TAG, "MHAIBOT_MIC_ONLY_AUTO_TASK_CREATE_FAILED");
        }
    }

    void StartSpeakerBeepDiagnostic() {
        if (audio_loopback_running_.exchange(true)) {
            ESP_LOGW(TAG, "MHAIBOT_SPEAKER_BEEP_BUSY");
            return;
        }

        BaseType_t created = xTaskCreate(&SpeakerBeepDiagnosticTaskEntry, "mhai_spk_beep",
            4096, this, tskIDLE_PRIORITY + 1, nullptr);
        if (created != pdPASS) {
            audio_loopback_running_.store(false);
            ESP_LOGE(TAG, "MHAIBOT_SPEAKER_BEEP_TASK_CREATE_FAILED");
        }
    }

    void StartMicOnlyDiagnostic() {
        if (audio_loopback_running_.exchange(true)) {
            ESP_LOGW(TAG, "MHAIBOT_MIC_ONLY_BUSY");
            return;
        }

        BaseType_t created = xTaskCreate(&MicOnlyDiagnosticTaskEntry, "mhai_mic_only",
            4096, this, tskIDLE_PRIORITY + 1, nullptr);
        if (created != pdPASS) {
            audio_loopback_running_.store(false);
            ESP_LOGE(TAG, "MHAIBOT_MIC_ONLY_TASK_CREATE_FAILED");
        }
    }

    void StartAudioLoopbackDiagnostic() {
        if (audio_loopback_running_.exchange(true)) {
            ESP_LOGW(TAG, "MHAIBOT_AUDIO_LOOPBACK_BUSY");
            return;
        }

        BaseType_t created = xTaskCreate(&AudioLoopbackDiagnosticTaskEntry, "mhai_audio_loopback",
            4096, this, tskIDLE_PRIORITY + 1, nullptr);
        if (created != pdPASS) {
            audio_loopback_running_.store(false);
            ESP_LOGE(TAG, "MHAIBOT_AUDIO_LOOPBACK_TASK_CREATE_FAILED");
        }
    }

    void SpeakerBeepDiagnosticTask() {
        AudioCodec* codec = GetAudioCodec();
        const int sample_rate = codec->output_sample_rate();
        const int tone_hz = 880;
        const int amplitude = 28000;
        const int chunk_samples = sample_rate / 50;
        std::vector<int16_t> pcm(chunk_samples);

        ESP_LOGI(TAG, "MHAIBOT_SPEAKER_BEEP_START sample_rate=%d hz=%d", sample_rate, tone_hz);

        codec->EnableOutput(true);
        for (int beep = 0; beep < 3; ++beep) {
            int phase = 0;
            const int half_period = sample_rate / (tone_hz * 2);
            for (int chunk = 0; chunk < 10; ++chunk) {
                for (int i = 0; i < chunk_samples; ++i) {
                    pcm[i] = (phase < half_period) ? amplitude : -amplitude;
                    phase = (phase + 1) % (half_period * 2);
                }
                codec->OutputData(pcm);
            }

            std::fill(pcm.begin(), pcm.end(), 0);
            for (int chunk = 0; chunk < 5; ++chunk) {
                codec->OutputData(pcm);
            }
        }

        vTaskDelay(pdMS_TO_TICKS(500));
        audio_loopback_running_.store(false);
        ESP_LOGI(TAG, "MHAIBOT_SPEAKER_BEEP_READY");
        vTaskDelete(nullptr);
    }

    void MicOnlyDiagnosticTask() {
        AudioCodec* codec = GetAudioCodec();
        const int sample_rate = codec->input_sample_rate();
        const int channels = std::max(1, codec->input_channels());
        const int frame_samples = std::max(160, sample_rate / 10) * channels;
        std::vector<int16_t> pcm(frame_samples);

        ESP_LOGI(TAG, "MHAIBOT_MIC_ONLY_START sample_rate=%d channels=%d frame_samples=%d duration_ms=6000",
            sample_rate, channels, frame_samples);
        ESP_LOGI(TAG, "MHAIBOT_MIC_ONLY_INSTRUCTION speak_now_then_pause");

        codec->EnableInput(true);
        codec->EnableOutput(true);
        for (int frame = 0; frame < 60; ++frame) {
            std::fill(pcm.begin(), pcm.end(), 0);
            codec->OutputData(pcm);
            bool ok = codec->InputData(pcm);

            int32_t peak = 0;
            int64_t sum_abs = 0;
            int64_t sum = 0;
            int32_t nonzero = 0;
            for (int16_t sample : pcm) {
                int32_t value = sample;
                int32_t abs_value = value < 0 ? -value : value;
                peak = std::max(peak, abs_value);
                sum_abs += abs_value;
                sum += value;
                if (value != 0) {
                    ++nonzero;
                }
            }

            const int32_t avg_abs = pcm.empty() ? 0 : static_cast<int32_t>(sum_abs / pcm.size());
            const int32_t mean = pcm.empty() ? 0 : static_cast<int32_t>(sum / static_cast<int64_t>(pcm.size()));
            ESP_LOGI(TAG, "MHAIBOT_MIC_ONLY frame=%02d ok=%d peak=%ld avg_abs=%ld mean=%ld nonzero=%ld first=%d",
                frame, ok ? 1 : 0, static_cast<long>(peak), static_cast<long>(avg_abs),
                static_cast<long>(mean), static_cast<long>(nonzero), pcm.empty() ? 0 : pcm.front());
            vTaskDelay(pdMS_TO_TICKS(100));
        }

        codec->EnableInput(false);
        codec->EnableOutput(false);
        vTaskDelay(pdMS_TO_TICKS(200));
        audio_loopback_running_.store(false);
        ESP_LOGI(TAG, "MHAIBOT_MIC_ONLY_READY");
        vTaskDelete(nullptr);
    }

    void AudioLoopbackDiagnosticTask() {
        auto& app = Application::GetInstance();
        ESP_LOGI(TAG, "MHAIBOT_AUDIO_LOOPBACK_START record_ms=3000");
        app.Schedule([&app]() {
            DeviceState state = app.GetDeviceState();
            if (state != kDeviceStateWifiConfiguring && state != kDeviceStateAudioTesting) {
                app.SetDeviceState(kDeviceStateWifiConfiguring);
            }
            app.GetAudioService().EnableAudioTesting(true);
            app.SetDeviceState(kDeviceStateAudioTesting);
        });

        vTaskDelay(pdMS_TO_TICKS(3000));

        ESP_LOGI(TAG, "MHAIBOT_AUDIO_LOOPBACK_STOP_AND_PLAY");
        app.Schedule([&app]() {
            app.GetAudioService().EnableAudioTesting(false);
            app.SetDeviceState(kDeviceStateWifiConfiguring);
            app.SetDeviceState(kDeviceStateActivating);
            app.SetDeviceState(kDeviceStateIdle);
        });

        vTaskDelay(pdMS_TO_TICKS(500));
        audio_loopback_running_.store(false);
        ESP_LOGI(TAG, "MHAIBOT_AUDIO_LOOPBACK_READY");
        vTaskDelete(nullptr);
    }
#endif

    void InitializeTools() {
        auto& mcp_server = McpServer::GetInstance();
        mcp_server.AddTool("self.sensors.get_status",
            "Return Mhaibot sensor bring-up status for touch, IMU, RTC, and future PIR/camera capability placeholders.",
            PropertyList(), [this](const PropertyList&) -> ReturnValue {
                return sensor_hub_->GetStatusJson();
            });
        mcp_server.AddTool("self.sensors.get_motion",
            "Return one read-only QMI8658 accelerometer and gyroscope sample. This does not change robot behavior.",
            PropertyList(), [this](const PropertyList&) -> ReturnValue {
                return sensor_hub_->GetMotionJson();
            });
        mcp_server.AddTool("self.sensors.get_rtc_time",
            "Return the PCF85063 RTC time registers and clock integrity status. This does not set the clock.",
            PropertyList(), [this](const PropertyList&) -> ReturnValue {
                return sensor_hub_->GetRtcJson();
            });
        mcp_server.AddTool("self.sensors.get_touch_last_event",
            "Return board-level CST816T touch initialization state and the last board-observed touch event.",
            PropertyList(), [this](const PropertyList&) -> ReturnValue {
                return sensor_hub_->GetTouchJson();
            });
        mcp_server.AddTool("self.sensors.get_interaction_context",
            "Return read-only interpreted Mhaibot sensor context: posture, motion event, touch freshness, RTC time bucket, and suggested face label. This does not change robot behavior.",
            PropertyList(), [this](const PropertyList&) -> ReturnValue {
                return sensor_hub_->GetInteractionContextJson();
            });
    }

public:
    WaveshareEsp32s3TouchLcd169() : boot_button_(BOOT_BUTTON_GPIO) {
        InitializePowerControl();
        InitializeI2c();
        InitializeSensors();
        InitializeSpi();
        InitializeDisplay();
        InitializeTouch();
        InitializeButtons();
        InitializeTools();
        GetBacklight()->RestoreBrightness();
#if MHAIBOT_AUDIO_LOOPBACK_DIAGNOSTIC
        StartAutoMicOnlyDiagnostic();
#endif
    }

    AudioCodec* GetAudioCodec() override {
        static NoAudioCodecDuplex audio_codec(AUDIO_INPUT_SAMPLE_RATE, AUDIO_OUTPUT_SAMPLE_RATE,
            AUDIO_I2S_GPIO_BCLK, AUDIO_I2S_GPIO_WS, AUDIO_I2S_GPIO_DOUT, AUDIO_I2S_GPIO_DIN,
            I2S_STD_SLOT_LEFT);
        return &audio_codec;
    }

    Display* GetDisplay() override {
        return display_;
    }

    Backlight* GetBacklight() override {
        static PwmBacklight backlight(DISPLAY_BACKLIGHT_PIN, DISPLAY_BACKLIGHT_OUTPUT_INVERT);
        return &backlight;
    }
};

DECLARE_BOARD(WaveshareEsp32s3TouchLcd169);
