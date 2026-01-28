#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_err.h"

typedef struct {
    gpio_num_t bl_gpio;
    ledc_mode_t mode;        // LEDC_LOW_SPEED_MODE
    ledc_timer_t timer;      // LEDC_TIMER_0
    ledc_channel_t channel;  // LEDC_CHANNEL_0
    uint32_t freq_hz;        // e.g. 5000
    uint8_t duty_bits;       // e.g. 8 (0..255)
    bool inverted;           // true if BL transistor inverts
} tft_bl_cfg_t;

esp_err_t tft_bl_init(const tft_bl_cfg_t* cfg);
esp_err_t tft_bl_set_percent(uint8_t percent);  // 0..100

#ifdef __cplusplus
}
#endif