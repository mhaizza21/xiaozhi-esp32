#include "application.h"
#include "audio/audio_codec.h"
#include "button.h"
#include <esp_lcd_gc9a01.h>
#include "config.h"
#include "mhaibot_display.h"
#include "wifi_board.h"

// Diagnostic-only. Flip to 1 to build the display-silent variant, and back to 0
// afterwards — this must not be left on in a normal build. Used on 2026-09-23 to
// show the display SPI contributes ~4dB to the mic noise floor; see
// hw-verification/2026-09-23-inmp441-mic/.
#ifndef MHAIBOT_MIC_NOISE_ISOLATION
#define MHAIBOT_MIC_NOISE_ISOLATION 0
#endif

#include <driver/spi_common.h>
#include <esp_err.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <vector>

#define TAG "MhaiBotGc9a01"

namespace {

class Inmp441MicOnlyAudioCodec final : public AudioCodec {
public:
    Inmp441MicOnlyAudioCodec() {
        input_sample_rate_ = AUDIO_INPUT_SAMPLE_RATE;
        output_sample_rate_ = AUDIO_OUTPUT_SAMPLE_RATE;
        input_channels_ = 1;
        output_channels_ = 1;
        duplex_ = false;

        i2s_chan_config_t channel_config = I2S_CHANNEL_DEFAULT_CONFIG(
            XIAOZHI_I2S_PORT(0), I2S_ROLE_MASTER);
        channel_config.dma_desc_num = AUDIO_CODEC_DMA_DESC_NUM;
        channel_config.dma_frame_num = AUDIO_CODEC_DMA_FRAME_NUM;
        ESP_ERROR_CHECK(i2s_new_channel(&channel_config, nullptr, &rx_handle_));

        i2s_std_config_t mic_config = {
            .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(AUDIO_INPUT_SAMPLE_RATE),
            .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(
                I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO),
            .gpio_cfg = {
                .mclk = I2S_GPIO_UNUSED,
                .bclk = AUDIO_I2S_MIC_GPIO_SCK,
                .ws = AUDIO_I2S_MIC_GPIO_WS,
                .dout = I2S_GPIO_UNUSED,
                .din = AUDIO_I2S_MIC_GPIO_DIN,
                .invert_flags = {
                    .mclk_inv = false,
                    .bclk_inv = false,
                    .ws_inv = false,
                },
            },
        };
        mic_config.slot_cfg.slot_mask = AUDIO_I2S_MIC_SLOT_MASK;
        ESP_ERROR_CHECK(i2s_channel_init_std_mode(rx_handle_, &mic_config));
        ESP_LOGI(TAG, "INMP441 mic ready: SCK=%d WS=%d SD=%d slot=left",
                 AUDIO_I2S_MIC_GPIO_SCK, AUDIO_I2S_MIC_GPIO_WS,
                 AUDIO_I2S_MIC_GPIO_DIN);
    }

    ~Inmp441MicOnlyAudioCodec() override {
        if (input_enabled_) {
            i2s_channel_disable(rx_handle_);
        }
        if (rx_handle_ != nullptr) {
            i2s_del_channel(rx_handle_);
        }
    }

protected:
    int Read(int16_t* dest, int samples) override {
        std::vector<int32_t> raw(samples);
        size_t bytes_read = 0;
        esp_err_t err = i2s_channel_read(rx_handle_, raw.data(),
                                         raw.size() * sizeof(int32_t),
                                         &bytes_read, pdMS_TO_TICKS(200));
        if (err != ESP_OK) {
            return 0;
        }

        const int samples_read = bytes_read / sizeof(int32_t);
        int nonzero = 0;
        int16_t peak = 0;
        for (int i = 0; i < samples_read; ++i) {
            // The INMP441 emits 24-bit data MSB-aligned in the 32-bit slot, so
            // >> 16 is unity gain into int16. Any boost on top of that clips:
            // the inherited >> 12 (16x) saturated on ambient noise alone, and
            // >> 14 (4x) still clipped 39% of speech windows while idling at
            // 38% of full scale. See hw-verification/2026-09-23-inmp441-mic/.
            int32_t sample = raw[i] >> 16;
            sample = std::clamp(sample,
                                static_cast<int32_t>(std::numeric_limits<int16_t>::min()),
                                static_cast<int32_t>(std::numeric_limits<int16_t>::max()));
            dest[i] = static_cast<int16_t>(sample);
            if (raw[i] != 0) {
                ++nonzero;
            }
            const int16_t magnitude = sample == std::numeric_limits<int16_t>::min()
                ? std::numeric_limits<int16_t>::max()
                : static_cast<int16_t>(std::abs(sample));
            peak = std::max(peak, magnitude);
        }

        // A frame is 10ms of audio, but the log line below only fires every 2s.
        // Reporting this frame's peak alone would therefore describe 0.5% of the
        // signal and miss speech almost entirely, so carry the peak across every
        // frame in the window and report the loudest. window_frames tells the
        // reader how much audio the number actually covers.
        window_peak_ = std::max(window_peak_, peak);
        window_nonzero_ = std::max(window_nonzero_, nonzero);
        ++window_frames_;

        const int64_t now = esp_timer_get_time();
        if (now - last_diagnostic_us_ >= 2000000) {
            ESP_LOGI(TAG,
                     "MHAIBOT_MIC_ONLY samples=%d window_frames=%d raw_nonzero=%d peak=%d",
                     samples_read, window_frames_, window_nonzero_, window_peak_);
            last_diagnostic_us_ = now;
            window_peak_ = 0;
            window_nonzero_ = 0;
            window_frames_ = 0;
        }
        return samples_read;
    }

    int Write(const int16_t* data, int samples) override {
        (void)data;
        const int delay_ms = std::max(1, samples * 1000 / output_sample_rate_);
        vTaskDelay(pdMS_TO_TICKS(delay_ms));
        return samples;
    }

    void EnableInput(bool enable) override {
        if (enable == input_enabled_) {
            return;
        }
        ESP_ERROR_CHECK(enable ? i2s_channel_enable(rx_handle_)
                               : i2s_channel_disable(rx_handle_));
        AudioCodec::EnableInput(enable);
    }

private:
    int64_t last_diagnostic_us_ = 0;
    int16_t window_peak_ = 0;
    int window_nonzero_ = 0;
    int window_frames_ = 0;
};

}  // namespace

class MhaiBotEsp32S3Gc9a01 final : public WifiBoard {
private:
    Button boot_button_;
    MhaiBotDisplay* display_ = nullptr;

    void InitializeSpi() {
        ESP_LOGI(TAG, "Initialize SPI3 display bus at %d Hz", DISPLAY_SPI_SCLK_HZ);
        spi_bus_config_t bus_config = {};
        bus_config.mosi_io_num = DISPLAY_MOSI_PIN;
        bus_config.miso_io_num = DISPLAY_MISO_PIN;
        bus_config.sclk_io_num = DISPLAY_SCK_PIN;
        bus_config.quadwp_io_num = GPIO_NUM_NC;
        bus_config.quadhd_io_num = GPIO_NUM_NC;
        bus_config.max_transfer_sz = DISPLAY_WIDTH * DISPLAY_HEIGHT * sizeof(uint16_t);
        ESP_ERROR_CHECK(spi_bus_initialize(LCD_SPI_HOST, &bus_config, SPI_DMA_CH_AUTO));
    }

    void InitializeDisplay() {
        ESP_LOGI(TAG, "Install GC9A01 panel IO");
        esp_lcd_panel_io_handle_t panel_io = nullptr;
        esp_lcd_panel_io_spi_config_t io_config = {};
        io_config.cs_gpio_num = DISPLAY_CS_PIN;
        io_config.dc_gpio_num = DISPLAY_DC_PIN;
        io_config.spi_mode = DISPLAY_SPI_MODE;
        io_config.pclk_hz = DISPLAY_SPI_SCLK_HZ;
        io_config.trans_queue_depth = 10;
        io_config.lcd_cmd_bits = 8;
        io_config.lcd_param_bits = 8;
        ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(LCD_SPI_HOST, &io_config, &panel_io));

        ESP_LOGI(TAG, "Install GC9A01 panel driver");
        esp_lcd_panel_handle_t panel = nullptr;
        esp_lcd_panel_dev_config_t panel_config = {};
        panel_config.reset_gpio_num = DISPLAY_RST_PIN;
        panel_config.rgb_ele_order = DISPLAY_RGB_ORDER;
        panel_config.bits_per_pixel = 16;
        ESP_ERROR_CHECK(esp_lcd_new_panel_gc9a01(panel_io, &panel_config, &panel));
        ESP_ERROR_CHECK(esp_lcd_panel_reset(panel));
        ESP_ERROR_CHECK(esp_lcd_panel_init(panel));
        ESP_ERROR_CHECK(esp_lcd_panel_invert_color(panel, DISPLAY_INVERT_COLOR));
        ESP_ERROR_CHECK(esp_lcd_panel_swap_xy(panel, DISPLAY_SWAP_XY));
        ESP_ERROR_CHECK(esp_lcd_panel_mirror(panel, DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y));
        ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel, true));

        display_ = new MhaiBotDisplay(panel_io, panel, DISPLAY_WIDTH, DISPLAY_HEIGHT,
                                      DISPLAY_OFFSET_X, DISPLAY_OFFSET_Y, DISPLAY_MIRROR_X,
                                      DISPLAY_MIRROR_Y, DISPLAY_SWAP_XY);
    }

    void InitializeButtons() {
        boot_button_.OnClick([this]() {
            auto& app = Application::GetInstance();
            if (app.GetDeviceState() == kDeviceStateStarting) {
                EnterWifiConfigMode();
                return;
            }
            app.ToggleChatState();
        });
    }

public:
    MhaiBotEsp32S3Gc9a01() : boot_button_(BOOT_BUTTON_GPIO) {
#if MHAIBOT_MIC_NOISE_ISOLATION
        // Temporary diagnostic build: leave the display bus entirely unstarted so
        // the 20MHz SPI on GPIO11/12 is silent, then compare the mic noise floor
        // against a normal build. Tells us whether the floor is electrical
        // coupling from the display or genuine acoustic noise. Delete this block
        // once hw-verification/2026-09-23-inmp441-mic/ records the answer.
        ESP_LOGW(TAG, "MHAIBOT_MIC_NOISE_ISOLATION: display not initialized");
#else
        InitializeSpi();
        InitializeDisplay();
#endif
        InitializeButtons();
        ESP_LOGI(TAG, "Display and INMP441 mic initialized; speaker hardware is disabled");
    }

    AudioCodec* GetAudioCodec() override {
        static Inmp441MicOnlyAudioCodec codec;
        return &codec;
    }

    // display_ is null in the MHAIBOT_MIC_NOISE_ISOLATION build; fall back to the
    // base class's NoDisplay so the rest of the app has a valid object to call.
    Display* GetDisplay() override {
        return display_ != nullptr ? display_ : WifiBoard::GetDisplay();
    }
};

DECLARE_BOARD(MhaiBotEsp32S3Gc9a01);
