# esp_idf_st7735

ESP-IDF driver for ST7735S SPI TFT displays.

## Features
- SPI init + basic LCD init
- Pixel/shape drawing + text (Fontx)
- Optional framebuffer flush
- PNG rendering from file or memory

## Requirements
- ESP-IDF
- SPI master driver
- `pngle` + `decode_png` (for PNG rendering)
- Fontx helpers (for text)

## Usage
1. Initialize SPI and LCD:

```c
TFT_t dev;
spi_master_init(&dev, GPIO_NUM_23, GPIO_NUM_18, GPIO_NUM_5, GPIO_NUM_16, GPIO_NUM_17, HSPI_HOST);
lcdInit(&dev, 128, 160, 0, 0, false);
```

2. Draw something:

```c
lcdFillScreen(&dev, 0x0000);
lcdDrawPixel(&dev, 10, 10, 0xFFFF);
```

3. If using framebuffer, call:

```c
lcdDrawFinish(&dev);
```

## Source
- ST7735S init sequence based on the ST7735S datasheet.
- PNG decoding uses `pngle` (MIT, © 2019 kikuchan) included in this component.
- JPEG decoding uses ESP-IDF ROM `tjpgd`.

## Notes
- Color format is RGB565.
- PNG APIs: `lcdDrawPngFile()` and `lcdDrawPngData()`.
