idf_component_register(
    SRCS "st7789.c" "fontx.c" "decode_jpeg.c" "decode_png.c" "pngle.c"
    INCLUDE_DIRS "includes"
    REQUIRES driver esp_system esp_driver_spi esp_driver_gpio # <-- 确保后面只有这两个系统库，绝对不能有任何跟 st7789 相关的字眼！
)
