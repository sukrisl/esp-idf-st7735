idf_component_register(
    SRCS
        "decode_jpeg.c"
        "decode_png.c"
        "fontx.c"
        "pngle.c"
        "st7735s.c"
        "tft_backlight.c"
    INCLUDE_DIRS
        "."
    REQUIRES
        driver spiffs
)