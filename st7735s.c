#include "st7735s.h"
#include <driver/gpio.h>
#include <driver/spi_master.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "decode_png.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "pngle.h"

#define _DEBUG_ 0

typedef struct {
    const uint8_t* data;
    size_t len;
    size_t pos;
} png_mem_stream_t;

#define SPI_CMD_MODE 0
#define SPI_DATA_MODE 1
#define SPI_FREQUENCY SPI_MASTER_FREQ_26M

static const char* TAG = "st7735s";

void spi_master_init(TFT_t* dev, gpio_num_t GPIO_MOSI, gpio_num_t GPIO_SCLK, gpio_num_t GPIO_CS, gpio_num_t GPIO_DC,
                     gpio_num_t GPIO_RESET, spi_host_device_t host_id) {
    ESP_ERROR_CHECK(gpio_reset_pin(GPIO_CS));
    ESP_ERROR_CHECK(gpio_set_direction(GPIO_CS, GPIO_MODE_OUTPUT));
    ESP_ERROR_CHECK(gpio_set_level(GPIO_CS, 0));

    ESP_ERROR_CHECK(gpio_reset_pin(GPIO_DC));
    ESP_ERROR_CHECK(gpio_set_direction(GPIO_DC, GPIO_MODE_OUTPUT));
    ESP_ERROR_CHECK(gpio_set_level(GPIO_DC, 0));

    ESP_ERROR_CHECK(gpio_reset_pin(GPIO_RESET));
    ESP_ERROR_CHECK(gpio_set_direction(GPIO_RESET, GPIO_MODE_OUTPUT));
    ESP_ERROR_CHECK(gpio_set_level(GPIO_RESET, 0));

    vTaskDelay(pdMS_TO_TICKS(100));
    ESP_ERROR_CHECK(gpio_set_level(GPIO_RESET, 1));

    spi_bus_config_t buscfg = {.sclk_io_num = GPIO_SCLK,
                               .mosi_io_num = GPIO_MOSI,
                               .miso_io_num = -1,
                               .quadwp_io_num = -1,
                               .quadhd_io_num = -1};

    esp_err_t ret = spi_bus_initialize(host_id, &buscfg, SPI_DMA_CH_AUTO);
    ESP_LOGD(TAG, "spi_bus_initialize=%d", ret);
    assert(ret == ESP_OK || ret == ESP_ERR_INVALID_STATE);

    spi_device_interface_config_t devcfg = {
        .clock_speed_hz = SPI_FREQUENCY,
        .spics_io_num = GPIO_CS,
        .queue_size = 7,
        .flags = SPI_DEVICE_NO_DUMMY,
    };

    ESP_ERROR_CHECK(spi_bus_add_device(host_id, &devcfg, &dev->_SPIHandle));
    ESP_LOGD(TAG, "spi_bus_add_device=%d", ret);
    dev->_dc = GPIO_DC;
}

bool spi_master_write_byte(spi_device_handle_t SPIHandle, const uint8_t* Data, size_t DataLength) {
    spi_transaction_t SPITransaction;

    if (DataLength > 0) {
        memset(&SPITransaction, 0, sizeof(spi_transaction_t));
        SPITransaction.length = DataLength * 8;
        SPITransaction.tx_buffer = Data;
        ESP_ERROR_CHECK(spi_device_transmit(SPIHandle, &SPITransaction));
    }

    return true;
}

bool spi_master_write_command(TFT_t* dev, uint8_t cmd) {
    uint8_t Byte = cmd;
    ESP_ERROR_CHECK(gpio_set_level(dev->_dc, SPI_CMD_MODE));
    return spi_master_write_byte(dev->_SPIHandle, &Byte, 1);
}

bool spi_master_write_data_byte(TFT_t* dev, uint8_t data) {
    uint8_t Byte = data;
    ESP_ERROR_CHECK((gpio_set_level(dev->_dc, SPI_DATA_MODE)));
    return spi_master_write_byte(dev->_SPIHandle, &Byte, 1);
}

bool spi_master_write_data_word(TFT_t* dev, uint16_t data, int flag) {
    uint8_t Byte[2];
    Byte[0] = (data >> 8) & 0xFF;
    Byte[1] = data & 0xFF;
    if (flag) printf("spi_master_write_data_word Byte=%02x %02x\n", Byte[0], Byte[1]);
    ESP_ERROR_CHECK(gpio_set_level(dev->_dc, SPI_DATA_MODE));
    return spi_master_write_byte(dev->_SPIHandle, Byte, 2);
}

bool spi_master_write_addr(TFT_t* dev, uint16_t addr1, uint16_t addr2) {
    static uint8_t Byte[4];
    Byte[0] = (addr1 >> 8) & 0xFF;
    Byte[1] = addr1 & 0xFF;
    Byte[2] = (addr2 >> 8) & 0xFF;
    Byte[3] = addr2 & 0xFF;
    ESP_ERROR_CHECK(gpio_set_level(dev->_dc, SPI_DATA_MODE));
    return spi_master_write_byte(dev->_SPIHandle, Byte, 4);
}

bool spi_master_write_color(TFT_t* dev, uint16_t color, uint16_t size) {
    static uint8_t Byte[1024];
    int index = 0;
    for (int i = 0; i < size; i++) {
        Byte[index++] = (color >> 8) & 0xFF;
        Byte[index++] = color & 0xFF;
    }
    ESP_ERROR_CHECK(gpio_set_level(dev->_dc, SPI_DATA_MODE));
    return spi_master_write_byte(dev->_SPIHandle, Byte, size * 2);
}

// Add 202001
bool spi_master_write_colors(TFT_t* dev, uint16_t* colors, uint16_t size) {
    static uint8_t Byte[1024];
    int index = 0;
    for (int i = 0; i < size; i++) {
        Byte[index++] = (colors[i] >> 8) & 0xFF;
        Byte[index++] = colors[i] & 0xFF;
    }
    ESP_ERROR_CHECK(gpio_set_level(dev->_dc, SPI_DATA_MODE));
    return spi_master_write_byte(dev->_SPIHandle, Byte, size * 2);
}

void delayMS(int ms) {
    int _ms = ms + (portTICK_PERIOD_MS - 1);
    TickType_t xTicksToDelay = _ms / portTICK_PERIOD_MS;
    ESP_LOGD(TAG, "ms=%d _ms=%d portTICK_PERIOD_MS=%" PRIu32 " xTicksToDelay=%" PRIu32, ms, _ms, portTICK_PERIOD_MS,
             xTicksToDelay);
    vTaskDelay(xTicksToDelay);
}

void lcdInit(TFT_t* dev, int width, int height, int offsetx, int offsety, bool frame_buffer) {
    dev->_width = width;
    dev->_height = height;
    dev->_offsetx = offsetx;
    dev->_offsety = offsety;
    dev->_font_direction = DIRECTION0;
    dev->_font_fill = true;
    dev->_font_underline = false;

    spi_master_write_command(dev, 0x01);  // Software Reset
    delayMS(150);

    spi_master_write_command(dev, 0x11);  // Sleep Out
    delayMS(255);

    spi_master_write_command(dev, 0xB1);  // Frame Rate Control (In normal mode/ Full colors)
    spi_master_write_data_byte(dev, 0x01);
    spi_master_write_data_byte(dev, 0x2C);
    spi_master_write_data_byte(dev, 0x2D);

    spi_master_write_command(dev, 0xB2);  // Frame Rate Control (In Idle mode/ 8-colors)
    spi_master_write_data_byte(dev, 0x01);
    spi_master_write_data_byte(dev, 0x2C);
    spi_master_write_data_byte(dev, 0x2D);

    spi_master_write_command(dev, 0xB3);  // Frame Rate Control (In Partial mode/ full colors)
    spi_master_write_data_byte(dev, 0x01);
    spi_master_write_data_byte(dev, 0x2C);
    spi_master_write_data_byte(dev, 0x2D);
    spi_master_write_data_byte(dev, 0x01);
    spi_master_write_data_byte(dev, 0x2C);
    spi_master_write_data_byte(dev, 0x2D);

    spi_master_write_command(dev, 0xB4);  // Display Inversion Control
    spi_master_write_data_byte(dev, 0x07);

    spi_master_write_command(dev, 0xC0);  // Power Control 1
    spi_master_write_data_byte(dev, 0xA2);
    spi_master_write_data_byte(dev, 0x02);
    spi_master_write_data_byte(dev, 0x84);

    spi_master_write_command(dev, 0xC1);  // Power Control 2
    spi_master_write_data_byte(dev, 0xC5);

    spi_master_write_command(dev, 0xC2);  // Power Control 3 (in Normal mode/ Full colors)
    spi_master_write_data_byte(dev, 0x0A);
    spi_master_write_data_byte(dev, 0x00);

    spi_master_write_command(dev, 0xC3);  // Power Control 4 (in Idle mode/ 8-colors)
    spi_master_write_data_byte(dev, 0x8A);
    spi_master_write_data_byte(dev, 0x2A);

    spi_master_write_command(dev, 0xC4);  // Power Control 5 (in Partial mode/ full-colors)
    spi_master_write_data_byte(dev, 0x8A);
    spi_master_write_data_byte(dev, 0xEE);

    spi_master_write_command(dev, 0xC5);  // VCOM Control 1
    spi_master_write_data_byte(dev, 0x0E);

    spi_master_write_command(dev, 0x20);  // Display Inversion Off

    spi_master_write_command(dev, 0x36);  // Memory Data Access Control
    // spi_master_write_data_byte(dev, 0xC8);  // BGR color filter panel
    // spi_master_write_data_byte(dev, 0xC0);  // RGB color filter panel
    spi_master_write_data_byte(dev, 0x00);  // RGB color filter panel

    spi_master_write_command(dev, 0x3A);    // Interface Pixel Format
    spi_master_write_data_byte(dev, 0x05);  // 16-bit/pixel 65K-Colors(RGB 5-6-5-bit Input)

    spi_master_write_command(dev, 0x2A);  // Column Address Set
    spi_master_write_data_byte(dev, 0x00);
    spi_master_write_data_byte(dev, 0x02);
    spi_master_write_data_byte(dev, 0x00);
    spi_master_write_data_byte(dev, 0x81);

    spi_master_write_command(dev, 0x2B);  // Row Address Set
    spi_master_write_data_byte(dev, 0x00);
    spi_master_write_data_byte(dev, 0x01);
    spi_master_write_data_byte(dev, 0x00);
    spi_master_write_data_byte(dev, 0xA0);

    // spi_master_write_command(dev, 0x21);  // Display Inversion On

    spi_master_write_command(dev, 0xE0);  // Gamma (‘+’polarity) Correction Characteristics Setting
    spi_master_write_data_byte(dev, 0x02);
    spi_master_write_data_byte(dev, 0x1C);
    spi_master_write_data_byte(dev, 0x07);
    spi_master_write_data_byte(dev, 0x12);
    spi_master_write_data_byte(dev, 0x37);
    spi_master_write_data_byte(dev, 0x32);
    spi_master_write_data_byte(dev, 0x29);
    spi_master_write_data_byte(dev, 0x2D);
    spi_master_write_data_byte(dev, 0x29);
    spi_master_write_data_byte(dev, 0x25);
    spi_master_write_data_byte(dev, 0x2B);
    spi_master_write_data_byte(dev, 0x39);
    spi_master_write_data_byte(dev, 0x00);
    spi_master_write_data_byte(dev, 0x01);
    spi_master_write_data_byte(dev, 0x03);
    spi_master_write_data_byte(dev, 0x10);

    spi_master_write_command(dev, 0xE1);  // Gamma ‘-’polarity Correction Characteristics Setting
    spi_master_write_data_byte(dev, 0x03);
    spi_master_write_data_byte(dev, 0x1D);
    spi_master_write_data_byte(dev, 0x07);
    spi_master_write_data_byte(dev, 0x06);
    spi_master_write_data_byte(dev, 0x2E);
    spi_master_write_data_byte(dev, 0x2C);
    spi_master_write_data_byte(dev, 0x29);
    spi_master_write_data_byte(dev, 0x2D);
    spi_master_write_data_byte(dev, 0x2E);
    spi_master_write_data_byte(dev, 0x2E);
    spi_master_write_data_byte(dev, 0x37);
    spi_master_write_data_byte(dev, 0x3F);
    spi_master_write_data_byte(dev, 0x00);
    spi_master_write_data_byte(dev, 0x00);
    spi_master_write_data_byte(dev, 0x02);
    spi_master_write_data_byte(dev, 0x10);

    spi_master_write_command(dev, 0x13);  // Normal Display Mode On
    delayMS(10);

    spi_master_write_command(dev, 0x29);  // Display On
    delayMS(100);

    dev->_use_frame_buffer = false;
    if (frame_buffer) {
        dev->_frame_buffer = heap_caps_malloc(sizeof(uint16_t) * width * height, MALLOC_CAP_DMA);
        if (dev->_frame_buffer == NULL) {
            ESP_LOGE(TAG, "heap_caps_malloc fail");
        } else {
            ESP_LOGI(TAG, "heap_caps_malloc success");
            dev->_use_frame_buffer = true;
        }
    }
}

void lcdDrawPixel(TFT_t* dev, uint16_t x, uint16_t y, uint16_t color) {
    if (x >= dev->_width) return;
    if (y >= dev->_height) return;

    if (dev->_use_frame_buffer) {
        dev->_frame_buffer[y * dev->_width + x] = color;
    } else {
        uint16_t _x = x + dev->_offsetx;
        uint16_t _y = y + dev->_offsety;
        spi_master_write_command(dev, 0x2A);  // set column(x) address
        spi_master_write_addr(dev, _x, _x);
        spi_master_write_command(dev, 0x2B);  // set Page(y) address
        spi_master_write_addr(dev, _y, _y);
        spi_master_write_command(dev, 0x2C);  //	Memory Write
        spi_master_write_data_word(dev, color, 0);
    }
}

void lcdDrawMultiPixels(TFT_t* dev, uint16_t x, uint16_t y, uint16_t size, uint16_t* colors) {
    if (x + size > dev->_width) return;
    if (y >= dev->_height) return;

    if (dev->_use_frame_buffer) {
        uint16_t _x1 = x;
        uint16_t _x2 = _x1 + (size - 1);
        uint16_t _y1 = y;
        uint16_t _y2 = _y1;
        int16_t index = 0;
        for (int16_t j = _y1; j <= _y2; j++) {
            for (int16_t i = _x1; i <= _x2; i++) {
                dev->_frame_buffer[j * dev->_width + i] = colors[index++];
            }
        }
    } else {
        uint16_t _x1 = x + dev->_offsetx;
        uint16_t _x2 = _x1 + (size - 1);
        uint16_t _y1 = y + dev->_offsety;
        uint16_t _y2 = _y1;

        spi_master_write_command(dev, 0x2A);  // set column(x) address
        spi_master_write_addr(dev, _x1, _x2);
        spi_master_write_command(dev, 0x2B);  // set Page(y) address
        spi_master_write_addr(dev, _y1, _y2);
        spi_master_write_command(dev, 0x2C);  //	Memory Write
        spi_master_write_colors(dev, colors, size);
    }
}

void lcdDrawFillRect(TFT_t* dev, uint16_t x_start, uint16_t y_start, uint16_t x_end, uint16_t y_end, uint16_t color) {
    if (x_start >= dev->_width) return;
    if (x_end >= dev->_width) x_end = dev->_width - 1;
    if (y_start >= dev->_height) return;
    if (y_end >= dev->_height) y_end = dev->_height - 1;

    if (dev->_use_frame_buffer) {
        for (int16_t j = y_start; j <= y_end; j++) {
            for (int16_t i = x_start; i <= x_end; i++) {
                dev->_frame_buffer[j * dev->_width + i] = color;
            }
        }
    } else {
        uint16_t _x1 = x_start + dev->_offsetx;
        uint16_t _x2 = x_end + dev->_offsetx;
        uint16_t _y1 = y_start + dev->_offsety;
        uint16_t _y2 = y_end + dev->_offsety;

        spi_master_write_command(dev, 0x2A);  // set column(x) address
        spi_master_write_addr(dev, _x1, _x2);
        spi_master_write_command(dev, 0x2B);  // set Page(y) address
        spi_master_write_addr(dev, _y1, _y2);
        spi_master_write_command(dev, 0x2C);  //	Memory Write
        for (int i = _x1; i <= _x2; i++) {
            uint16_t size = _y2 - _y1 + 1;
            spi_master_write_color(dev, color, size);
        }
    }
}

void lcdDisplayOff(TFT_t* dev) {
    spi_master_write_command(dev, 0x28);  // Display off
}

void lcdDisplayOn(TFT_t* dev) {
    spi_master_write_command(dev, 0x29);  // Display on
}

void lcdFillScreen(TFT_t* dev, uint16_t color) { lcdDrawFillRect(dev, 0, 0, dev->_width - 1, dev->_height - 1, color); }

void lcdDrawLine(TFT_t* dev, uint16_t x_start, uint16_t y_start, uint16_t x_end, uint16_t y_end, uint16_t color) {
    int i;
    int dx, dy;
    int sx, sy;
    int E;

    /* distance between two points */
    dx = (x_end > x_start) ? x_end - x_start : x_start - x_end;
    dy = (y_end > y_start) ? y_end - y_start : y_start - y_end;

    /* direction of two point */
    sx = (x_end > x_start) ? 1 : -1;
    sy = (y_end > y_start) ? 1 : -1;

    /* inclination < 1 */
    if (dx > dy) {
        E = -dx;
        for (i = 0; i <= dx; i++) {
            lcdDrawPixel(dev, x_start, y_start, color);
            x_start += sx;
            E += 2 * dy;
            if (E >= 0) {
                y_start += sy;
                E -= 2 * dx;
            }
        }

        /* inclination >= 1 */
    } else {
        E = -dy;
        for (i = 0; i <= dy; i++) {
            lcdDrawPixel(dev, x_start, y_start, color);
            y_start += sy;
            E += 2 * dx;
            if (E >= 0) {
                x_start += sx;
                E -= 2 * dy;
            }
        }
    }
}

void lcdDrawRect(TFT_t* dev, uint16_t x_start, uint16_t y_start, uint16_t x_end, uint16_t y_end, uint16_t color) {
    lcdDrawLine(dev, x_start, y_start, x_end, y_start, color);
    lcdDrawLine(dev, x_end, y_start, x_end, y_end, color);
    lcdDrawLine(dev, x_end, y_end, x_start, y_end, color);
    lcdDrawLine(dev, x_start, y_end, x_start, y_start, color);
}

void lcdDrawCircle(TFT_t* dev, uint16_t x0, uint16_t y0, uint16_t r, uint16_t color) {
    int x;
    int y;
    int err;
    int old_err;

    x = 0;
    y = -r;
    err = 2 - 2 * r;
    do {
        lcdDrawPixel(dev, x0 - x, y0 + y, color);
        lcdDrawPixel(dev, x0 - y, y0 - x, color);
        lcdDrawPixel(dev, x0 + x, y0 - y, color);
        lcdDrawPixel(dev, x0 + y, y0 + x, color);
        if ((old_err = err) <= x) err += ++x * 2 + 1;
        if (old_err > y || err > x) err += ++y * 2 + 1;
    } while (y < 0);
}

void lcdDrawFillCircle(TFT_t* dev, uint16_t x0, uint16_t y0, uint16_t r, uint16_t color) {
    int x;
    int y;
    int err;
    int old_err;
    int ChangeX;

    x = 0;
    y = -r;
    err = 2 - 2 * r;
    ChangeX = 1;
    do {
        if (ChangeX) {
            lcdDrawLine(dev, x0 - x, y0 - y, x0 - x, y0 + y, color);
            lcdDrawLine(dev, x0 + x, y0 - y, x0 + x, y0 + y, color);
        }  // endif
        ChangeX = (old_err = err) <= x;
        if (ChangeX) err += ++x * 2 + 1;
        if (old_err > y || err > x) err += ++y * 2 + 1;
    } while (y <= 0);
}

void lcdDrawRoundRect(TFT_t* dev, uint16_t x_start, uint16_t y_start, uint16_t x_end, uint16_t y_end, uint16_t r,
                      uint16_t color) {
    int x;
    int y;
    int err;
    int old_err;
    unsigned char temp;

    if (x_start > x_end) {
        temp = x_start;
        x_start = x_end;
        x_end = temp;
    }  // endif

    if (y_start > y_end) {
        temp = y_start;
        y_start = y_end;
        y_end = temp;
    }  // endif

    ESP_LOGD(TAG, "x_start=%d x_end=%d delta=%d r=%d", x_start, x_end, x_end - x_start, r);
    ESP_LOGD(TAG, "y_start=%d y_end=%d delta=%d r=%d", y_start, y_end, y_end - y_start, r);
    if (x_end - x_start < r) return;  // Add 20190517
    if (y_end - y_start < r) return;  // Add 20190517

    x = 0;
    y = -r;
    err = 2 - 2 * r;

    do {
        if (x) {
            lcdDrawPixel(dev, x_start + r - x, y_start + r + y, color);
            lcdDrawPixel(dev, x_end - r + x, y_start + r + y, color);
            lcdDrawPixel(dev, x_start + r - x, y_end - r - y, color);
            lcdDrawPixel(dev, x_end - r + x, y_end - r - y, color);
        }  // endif
        if ((old_err = err) <= x) err += ++x * 2 + 1;
        if (old_err > y || err > x) err += ++y * 2 + 1;
    } while (y < 0);

    ESP_LOGD(TAG, "x_start+r=%d x_end-r=%d", x_start + r, x_end - r);
    lcdDrawLine(dev, x_start + r, y_start, x_end - r, y_start, color);
    lcdDrawLine(dev, x_start + r, y_end, x_end - r, y_end, color);
    lcdDrawLine(dev, x_start, y_start + r, x_start, y_end - r, color);
    lcdDrawLine(dev, x_end, y_start + r, x_end, y_end - r, color);
}

// Draw arrow
// x_start:Start X coordinate
// y_start:Start Y coordinate
// x_end:End	X coordinate
// y_end:End	Y coordinate
// w:Width of the botom
// color:color
// Thanks http://k-hiura.cocolog-nifty.com/blog/2010/11/post-2a62.html
void lcdDrawArrow(TFT_t* dev, uint16_t x0, uint16_t y0, uint16_t x_start, uint16_t y_start, uint16_t w,
                  uint16_t color) {
    double Vx = x_start - x0;
    double Vy = y_start - y0;
    double v = sqrt(Vx * Vx + Vy * Vy);
    //	 printf("v=%f\n",v);
    double Ux = Vx / v;
    double Uy = Vy / v;

    uint16_t L[2], R[2];
    L[0] = x_start - Uy * w - Ux * v;
    L[1] = y_start + Ux * w - Uy * v;
    R[0] = x_start + Uy * w - Ux * v;
    R[1] = y_start - Ux * w - Uy * v;
    //	 printf("L=%d-%d R=%d-%d\n",L[0],L[1],R[0],R[1]);

    //	 lcdDrawLine(x0,y0,x_start,y_start,color);
    lcdDrawLine(dev, x_start, y_start, L[0], L[1], color);
    lcdDrawLine(dev, x_start, y_start, R[0], R[1], color);
    lcdDrawLine(dev, L[0], L[1], R[0], R[1], color);
}

void lcdDrawFillArrow(TFT_t* dev, uint16_t x0, uint16_t y0, uint16_t x_start, uint16_t y_start, uint16_t w,
                      uint16_t color) {
    double Vx = x_start - x0;
    double Vy = y_start - y0;
    double v = sqrt(Vx * Vx + Vy * Vy);
    //	 printf("v=%f\n",v);
    double Ux = Vx / v;
    double Uy = Vy / v;

    uint16_t L[2], R[2];
    L[0] = x_start - Uy * w - Ux * v;
    L[1] = y_start + Ux * w - Uy * v;
    R[0] = x_start + Uy * w - Ux * v;
    R[1] = y_start - Ux * w - Uy * v;
    //	 printf("L=%d-%d R=%d-%d\n",L[0],L[1],R[0],R[1]);

    lcdDrawLine(dev, x0, y0, x_start, y_start, color);
    lcdDrawLine(dev, x_start, y_start, L[0], L[1], color);
    lcdDrawLine(dev, x_start, y_start, R[0], R[1], color);
    lcdDrawLine(dev, L[0], L[1], R[0], R[1], color);

    int ww;
    for (ww = w - 1; ww > 0; ww--) {
        L[0] = x_start - Uy * ww - Ux * v;
        L[1] = y_start + Ux * ww - Uy * v;
        R[0] = x_start + Uy * ww - Ux * v;
        R[1] = y_start - Ux * ww - Uy * v;
        //	   printf("Fill>L=%d-%d R=%d-%d\n",L[0],L[1],R[0],R[1]);
        lcdDrawLine(dev, x_start, y_start, L[0], L[1], color);
        lcdDrawLine(dev, x_start, y_start, R[0], R[1], color);
    }
}

int lcdDrawChar(TFT_t* dev, FontxFile* fxs, uint16_t x, uint16_t y, uint8_t ascii, uint16_t color) {
    uint16_t xx, yy, bit, ofs;
    unsigned char fonts[128];  // font pattern
    unsigned char pw, ph;
    int h, w;
    uint16_t mask;
    bool rc;

    if (_DEBUG_) printf("_font_direction=%d x=%d y=%d\n", dev->_font_direction, x, y);
    rc = GetFontx(fxs, ascii, fonts, &pw, &ph);
    if (_DEBUG_) printf("GetFontx rc=%d pw=%d ph=%d\n", rc, pw, ph);
    if (_DEBUG_) ShowFont(fonts, pw, ph);
    if (!rc) return 0;

    uint16_t xd1 = 0;
    uint16_t yd1 = 0;
    uint16_t xd2 = 0;
    uint16_t yd2 = 0;
    uint16_t xss = 0;
    uint16_t yss = 0;
    uint16_t xsd = 0;
    uint16_t ysd = 0;
    uint16_t x0 = 0;
    uint16_t x_start = 0;
    uint16_t y0 = 0;
    uint16_t y_start = 0;
    int next = 0;
    if (dev->_font_direction == 0) {
        xd1 = +1;
        yd1 = +1;  // yd1 = -1;
        xd2 = 0;
        yd2 = 0;
        xss = x;
        yss = y - (ph - 1);  // yss =  y + ph - 1;
        xsd = 1;
        ysd = 0;
        next = x + pw;

        x0 = x;
        y0 = y - (ph - 1);
        x_start = x + (pw - 1);
        y_start = y;
    } else if (dev->_font_direction == 2) {
        xd1 = -1;
        yd1 = -1;  // yd1 = +1;
        xd2 = 0;
        yd2 = 0;
        xss = x;
        yss = y + ph + 1;  // yss =	y - ph + 1;
        xsd = 1;
        ysd = 0;
        next = x - pw;

        x0 = x - (pw - 1);
        y0 = y;
        x_start = x;
        y_start = y + (ph - 1);
    } else if (dev->_font_direction == 1) {
        xd1 = 0;
        yd1 = 0;
        xd2 = -1;
        yd2 = +1;  // yd2 = -1;
        xss = x + ph;
        yss = y;
        xsd = 0;
        ysd = 1;
        next = y + pw;  // next = y - pw;

        x0 = x;
        y0 = y;
        x_start = x + (ph - 1);
        y_start = y + (pw - 1);
    } else if (dev->_font_direction == 3) {
        xd1 = 0;
        yd1 = 0;
        xd2 = +1;
        yd2 = -1;            // yd2 = +1;
        xss = x - (ph - 1);  // xss =  x - ph - 1; BUG
        yss = y;
        xsd = 0;
        ysd = 1;
        next = y - pw;  // next = y + pw;

        x0 = x - (ph - 1);
        y0 = y - (pw - 1);
        x_start = x;
        y_start = y;
    }

    if (dev->_font_fill) lcdDrawFillRect(dev, x0, y0, x_start, y_start, dev->_font_fill_color);

    int bits;
    if (_DEBUG_) printf("xss=%d yss=%d\n", xss, yss);
    ofs = 0;
    yy = yss;
    xx = xss;
    for (h = 0; h < ph; h++) {
        if (xsd) xx = xss;
        if (ysd) yy = yss;
        //	  for(w=0;w<(pw/8);w++) {
        bits = pw;
        for (w = 0; w < ((pw + 4) / 8); w++) {
            mask = 0x80;
            for (bit = 0; bit < 8; bit++) {
                bits--;
                if (bits < 0) continue;
                // if(_DEBUG_)printf("xx=%d yy=%d mask=%02x fonts[%d]=%02x\n",xx,yy,mask,ofs,fonts[ofs]);
                if (fonts[ofs] & mask) {
                    lcdDrawPixel(dev, xx, yy, color);
                } else {
                    // if (dev->_font_fill) lcdDrawPixel(dev, xx, yy, dev->_font_fill_color);
                }
                if (h == (ph - 2) && dev->_font_underline) lcdDrawPixel(dev, xx, yy, dev->_font_underline_color);
                if (h == (ph - 1) && dev->_font_underline) lcdDrawPixel(dev, xx, yy, dev->_font_underline_color);
                xx = xx + xd1;
                yy = yy + yd2;
                mask = mask >> 1;
            }
            ofs++;
        }
        yy = yy + yd1;
        xx = xx + xd2;
    }

    if (next < 0) next = 0;
    return next;
}

int lcdDrawString(TFT_t* dev, FontxFile* fx, uint16_t x, uint16_t y, uint8_t* ascii, uint16_t color) {
    int length = strlen((char*)ascii);
    if (_DEBUG_) printf("lcdDrawString length=%d\n", length);
    for (int i = 0; i < length; i++) {
        if (_DEBUG_) printf("ascii[%d]=%x x=%d y=%d\n", i, ascii[i], x, y);
        if (dev->_font_direction == 0) x = lcdDrawChar(dev, fx, x, y, ascii[i], color);
        if (dev->_font_direction == 1) y = lcdDrawChar(dev, fx, x, y, ascii[i], color);
        if (dev->_font_direction == 2) x = lcdDrawChar(dev, fx, x, y, ascii[i], color);
        if (dev->_font_direction == 3) y = lcdDrawChar(dev, fx, x, y, ascii[i], color);
    }
    if (dev->_font_direction == 0) return x;
    if (dev->_font_direction == 2) return x;
    if (dev->_font_direction == 1) return y;
    if (dev->_font_direction == 3) return y;
    return 0;
}

int lcdDrawCode(TFT_t* dev, FontxFile* fx, uint16_t x, uint16_t y, uint8_t code, uint16_t color) {
    if (_DEBUG_) printf("code=%x x=%d y=%d\n", code, x, y);
    if (dev->_font_direction == 0) x = lcdDrawChar(dev, fx, x, y, code, color);
    if (dev->_font_direction == 1) y = lcdDrawChar(dev, fx, x, y, code, color);
    if (dev->_font_direction == 2) x = lcdDrawChar(dev, fx, x, y, code, color);
    if (dev->_font_direction == 3) y = lcdDrawChar(dev, fx, x, y, code, color);
    if (dev->_font_direction == 0) return x;
    if (dev->_font_direction == 2) return x;
    if (dev->_font_direction == 1) return y;
    if (dev->_font_direction == 3) return y;
    return 0;
}

#if 0
// Draw SJIS character
// x:X coordinate
// y:Y coordinate
// sjis: SJIS code
// color:color
int lcdDrawSJISChar(TFT_t * dev, FontxFile *fxs, uint16_t x,uint16_t y,uint16_t sjis,uint16_t color) {
	uint16_t xx,yy,bit,ofs;
	unsigned char fonts[128]; // font pattern
	unsigned char pw, ph;
	int h,w;
	uint16_t mask;
	bool rc;

	if(_DEBUG_)printf("_font_direction=%d\n",dev->_font_direction);
	//	sjis = UTF2SJIS(utf8);
	//if(_DEBUG_)printf("sjis=%04x\n",sjis);

	rc = GetFontx(fxs, sjis, fonts, &pw, &ph); // SJIS -> Font pattern
	if(_DEBUG_)printf("GetFontx rc=%d pw=%d ph=%d\n",rc,pw,ph);
	if (!rc) return 0;

	uint16_t xd1, yd1;
	uint16_t xd2, yd2;
	uint16_t xss, yss;
	uint16_t xsd, ysd;
	int next;
	if (dev->_font_direction == 0) {
		xd1 = +1;
		yd1 = -1;
		xd2 =  0;
		yd2 =  0;
		xss =  x;
		yss =  y + ph - 1;
		xsd =  1;
		ysd =  0;
		next = x + pw;
	} else if (dev->_font_direction == 2) {
		xd1 = -1;
		yd1 = +1;
		xd2 =  0;
		yd2 =  0;
		xss =  x;
		yss =  y - ph + 1;
		xsd =  1;
		ysd =  0;
		next = x - pw;
	} else if (dev->_font_direction == 1) {
		xd1 =  0;
		yd1 =  0;
		xd2 = -1;
		yd2 = -1;
		xss =  x + ph;
		yss =  y;
		xsd =  0;
		ysd =  1;
		next = y - pw;
	} else if (dev->_font_direction == 3) {
		xd1 =  0;
		yd1 =  0;
		xd2 = +1;
		yd2 = +1;
		xss =  x - ph - 1;
		yss =  y;
		xsd =  0;
		ysd =  1;
		next = y + pw;
	}

	int bits;
	if(_DEBUG_)printf("xss=%d yss=%d\n",xss,yss);
	ofs = 0;
	yy = yss;
	xx = xss;
	for(h=0;h<ph;h++) {
		if(xsd) xx = xss;
		if(ysd) yy = yss;
		//	  for(w=0;w<(pw/8);w++) {
		bits = pw;
		for(w=0;w<((pw+4)/8);w++) {
			mask = 0x80;
			for(bit=0;bit<8;bit++) {
				bits--;
				if (bits < 0) continue;
				//if(_DEBUG_)printf("xx=%d yy=%d mask=%02x fonts[%d]=%02x\n",xx,yy,mask,ofs,fonts[ofs]);
				if (fonts[ofs] & mask) {
					lcdDrawPixel(dev, xx, yy, color);
				} else {
					if (dev->_font_fill) lcdDrawPixel(dev, xx, yy, dev->_font_fill_color);
				}
				if (h == (ph-2) && dev->_font_underline)
					lcdDrawPixel(xx, yy, dev->_font_underline_color);
				if (h == (ph-1) && dev->_font_underline)
					lcdDrawPixel(xx, yy, dev->_font_underline_color);
				xx = xx + xd1;
				yy = yy + yd2;
				mask = mask >> 1;
			}
			ofs++;
		}
		yy = yy + yd1;
		xx = xx + xd2;
	}

	if (next < 0) next = 0;
	return next;
}

// Draw UTF8 character
// x:X coordinate
// y:Y coordinate
// utf8: UTF8 code
// color:color
int lcdDrawUTF8Char(TFT_t * dev, FontxFile *fx, uint16_t x,uint16_t y,uint8_t *utf8,uint16_t color) {
	uint16_t sjis[1];

	sjis[0] = UTF2SJIS(utf8);
	if(_DEBUG_)printf("sjis=%04x\n",sjis[0]);
	return lcdDrawSJISChar(dev, fx, x, y, sjis[0], color);
}

// Draw UTF8 string
// x:X coordinate
// y:Y coordinate
// utfs: UTF8 string
// color:color
int lcdDrawUTF8String(TFT_t * dev, FontxFile *fx, uint16_t x, uint16_t y, unsigned char *utfs, uint16_t color) {

	int i;
	int spos;
	uint16_t sjis[64];
	spos = String2SJIS(utfs, strlen((char *)utfs), sjis, 64);
	if(_DEBUG_)printf("spos=%d\n",spos);
	for(i=0;i<spos;i++) {
		if(_DEBUG_)printf("sjis[%d]=%x y=%d\n",i,sjis[i],y);
		if (dev->_font_direction == 0)
			x = lcdDrawSJISChar(dev, fx, x, y, sjis[i], color);
		if (dev->_font_direction == 1)
			y = lcdDrawSJISChar(dev, fx, x, y, sjis[i], color);
		if (dev->_font_direction == 2)
			x = lcdDrawSJISChar(dev, fx, x, y, sjis[i], color);
		if (dev->_font_direction == 3)
			y = lcdDrawSJISChar(dev, fx, x, y, sjis[i], color);
	}
	if (dev->_font_direction == 0) return x;
	if (dev->_font_direction == 2) return x;
	if (dev->_font_direction == 1) return y;
	if (dev->_font_direction == 3) return y;
	return 0;
}
#endif

void lcdSetFontDirection(TFT_t* dev, uint16_t dir) { dev->_font_direction = dir; }

void lcdSetFontFill(TFT_t* dev, uint16_t color) {
    dev->_font_fill = true;
    dev->_font_fill_color = color;
}

void lcdUnsetFontFill(TFT_t* dev) { dev->_font_fill = false; }

void lcdSetFontUnderLine(TFT_t* dev, uint16_t color) {
    dev->_font_underline = true;
    dev->_font_underline_color = color;
}

void lcdUnsetFontUnderLine(TFT_t* dev) { dev->_font_underline = false; }

void lcdDrawFinish(TFT_t* dev) {
    if (dev->_use_frame_buffer == false) return;

    spi_master_write_command(dev, 0x2A);  // set column(x) address
    spi_master_write_addr(dev, dev->_offsetx, dev->_offsetx + dev->_width - 1);
    spi_master_write_command(dev, 0x2B);  // set Page(y) address
    spi_master_write_addr(dev, dev->_offsety, dev->_offsety + dev->_height - 1);
    spi_master_write_command(dev, 0x2C);  // Memory Write

    // uint16_t size = dev->_width*dev->_height;
    uint32_t size = dev->_width * dev->_height;
    uint16_t* image = dev->_frame_buffer;
    while (size > 0) {
        // 1024 bytes per time.
        uint16_t bs = (size > 1024) ? 1024 : size;
        spi_master_write_colors(dev, image, bs);
        size -= bs;
        image += bs;
    }
    return;
}

static esp_err_t lcdRenderPngPixels(TFT_t* dev, pngle_t* pngle, uint16_t x, uint16_t y) {
    uint32_t img_w = pngle->imageWidth;
    uint32_t img_h = pngle->imageHeight;

    if (img_w == 0 || img_h == 0) {
        ESP_LOGE(TAG, "PNG image size is zero");
        return ESP_FAIL;
    }

    // Clip to display boundaries
    if (x >= dev->_width || y >= dev->_height) {
        ESP_LOGW(TAG, "PNG top-left is outside screen");
        return ESP_OK;
    }

    if (x + img_w > dev->_width) {
        img_w = dev->_width - x;
    }
    if (y + img_h > dev->_height) {
        img_h = dev->_height - y;
    }

    // Each row: use lcdDrawMultiPixels with pngle->pixels[row][0]
    for (uint32_t row = 0; row < img_h; ++row) {
        uint16_t* line = &pngle->pixels[row][0];
        lcdDrawMultiPixels(dev, x, (uint16_t)(y + row), (uint16_t)img_w, line);
    }

    return ESP_OK;
}

static esp_err_t lcdDecodePngStream(TFT_t* dev, int (*read_fn)(void* ctx, uint8_t* buf, size_t buf_size), void* ctx,
                                    uint16_t x, uint16_t y) {
    esp_err_t ret = ESP_OK;

    pngle_t* pngle = pngle_new(dev->_width, dev->_height);
    if (!pngle) {
        ESP_LOGE(TAG, "pngle_new failed");
        return ESP_ERR_NO_MEM;
    }

    // Pass display size to pngle (used by decode_png callbacks for scaling)
    pngle->screenWidth = dev->_width;
    pngle->screenHeight = dev->_height;

    // Hook up our callbacks from decode_png.c
    pngle_set_init_callback(pngle, png_init);
    pngle_set_draw_callback(pngle, png_draw);
    pngle_set_done_callback(pngle, png_finish);

    uint8_t buffer[1024];

    while (1) {
        int n = read_fn(ctx, buffer, sizeof(buffer));
        if (n < 0) {
            ESP_LOGE(TAG, "PNG read error");
            ret = ESP_FAIL;
            break;
        }
        if (n == 0) {
            // EOF
            break;
        }

        int fed = pngle_feed(pngle, buffer, (size_t)n);
        if (fed < 0) {
            ESP_LOGE(TAG, "pngle_feed error: %s", pngle_error(pngle));
            ret = ESP_FAIL;
            break;
        }
    }

    if (ret == ESP_OK) {
        ret = lcdRenderPngPixels(dev, pngle, x, y);
    }

    pngle_destroy(pngle, dev->_width, dev->_height);
    return ret;
}

// Simple FILE* reader
static int png_file_reader(void* ctx, uint8_t* buf, size_t buf_size) {
    FILE* fp = (FILE*)ctx;
    size_t n = fread(buf, 1, buf_size, fp);
    if (ferror(fp)) {
        return -1;  // error
    }
    return (int)n;  // 0 means EOF
}

esp_err_t lcdDrawPngFile(TFT_t* dev, const char* path, uint16_t x, uint16_t y) {
    FILE* fp = fopen(path, "rb");
    if (!fp) {
        ESP_LOGE(TAG, "Failed to open PNG file: %s", path);
        return ESP_FAIL;
    }

    esp_err_t ret = lcdDecodePngStream(dev, png_file_reader, fp, x, y);
    fclose(fp);
    return ret;
}

static int png_mem_reader(void* ctx, uint8_t* buf, size_t buf_size) {
    png_mem_stream_t* s = (png_mem_stream_t*)ctx;

    if (s->pos >= s->len) {
        return 0;  // EOF
    }

    size_t remaining = s->len - s->pos;
    if (buf_size > remaining) {
        buf_size = remaining;
    }

    memcpy(buf, s->data + s->pos, buf_size);
    s->pos += buf_size;
    return (int)buf_size;
}

esp_err_t lcdDrawPngData(TFT_t* dev, const uint8_t* png_data, size_t png_len, uint16_t x, uint16_t y) {
    png_mem_stream_t stream = {
        .data = png_data,
        .len = png_len,
        .pos = 0,
    };

    return lcdDecodePngStream(dev, png_mem_reader, &stream, x, y);
}
