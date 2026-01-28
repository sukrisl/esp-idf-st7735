#include "tft_backlight.h"
#include "esp_log.h"

static const char* TAG = "tft_bl";
static tft_bl_cfg_t s_cfg;
static bool s_inited = false;

esp_err_t tft_bl_init(const tft_bl_cfg_t* cfg) {
    if (!cfg) return ESP_ERR_INVALID_ARG;

    s_cfg = *cfg;

    // Configure LEDC timer
    ledc_timer_config_t tcfg = {
        .speed_mode = s_cfg.mode,
        .duty_resolution = (ledc_timer_bit_t)s_cfg.duty_bits,
        .timer_num = s_cfg.timer,
        .freq_hz = s_cfg.freq_hz,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&tcfg));

    // Configure LEDC channel
    ledc_channel_config_t ch = {
        .gpio_num = s_cfg.bl_gpio,
        .speed_mode = s_cfg.mode,
        .channel = s_cfg.channel,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = s_cfg.timer,
        .duty = 0,
        .hpoint = 0,
        .flags.output_invert = 0,
    };
    ESP_ERROR_CHECK(ledc_channel_config(&ch));

    // Default off
    tft_bl_set_percent(0);
    s_inited = true;

    ESP_LOGI(TAG, "Backlight on GPIO %d, %luHz, %u-bit", s_cfg.bl_gpio, s_cfg.freq_hz, s_cfg.duty_bits);
    return ESP_OK;
}

esp_err_t tft_bl_set_percent(uint8_t percent) {
    if (!s_inited) return ESP_ERR_INVALID_STATE;
    if (percent > 100) percent = 100;

    const uint32_t max_duty = (1u << s_cfg.duty_bits) - 1u;
    uint32_t duty = (max_duty * percent) / 100u;

    if (s_cfg.inverted) {
        duty = max_duty - duty;
    }

    ESP_ERROR_CHECK(ledc_set_duty(s_cfg.mode, s_cfg.channel, duty));
    ESP_ERROR_CHECK(ledc_update_duty(s_cfg.mode, s_cfg.channel));
    return ESP_OK;
}