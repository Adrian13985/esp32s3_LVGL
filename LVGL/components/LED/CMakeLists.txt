idf_component_register(
    SRCS "LED.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_driver_gpio     # <-- 核心：显式声明依赖 GPIO 驱动组件
)