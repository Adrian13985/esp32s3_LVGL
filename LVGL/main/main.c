#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// FreeRTOS 头文件
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// ESP-IDF 底层头文件
#include "esp_timer.h"
#include "esp_err.h"
#include "esp_log.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"

// 屏幕驱动与 LVGL
#include "st7789.h"
#include "lvgl.h"

static const char *TAG = "LVGL_PORT";

/* =========================================================
 * 硬件引脚配置 (请确保与你的实际接线一致)
 * ========================================================= */
#define CONFIG_WIDTH       240
#define CONFIG_HEIGHT      240
#define CONFIG_MOSI_GPIO   36   
#define CONFIG_SCLK_GPIO   35   
#define CONFIG_RESET_GPIO  37   
#define CONFIG_DC_GPIO     38   
#define CONFIG_CS_GPIO     39   
#define CONFIG_BL_GPIO     40   

// 全局 LCD 设备句柄
TFT_t dev;

/* =========================================================
 * 1. LVGL 显示刷新回调 (极速 DMA 发送)
 * ========================================================= */
static void disp_flush_cb(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *color_map)
{
    uint32_t size = (area->x2 - area->x1 + 1) * (area->y2 - area->y1 + 1);

    // 设置 ST7789 绘制窗口
    spi_master_write_command(&dev, 0x2A);
    spi_master_write_addr(&dev, area->x1, area->x2);
    spi_master_write_command(&dev, 0x2B);
    spi_master_write_addr(&dev, area->y1, area->y2);
    spi_master_write_command(&dev, 0x2C);

    // 切换至数据模式，直接使用 DMA 发送 LVGL 渲染好的缓存
    gpio_set_level(dev._dc, 1); 
    spi_transaction_t t;
    memset(&t, 0, sizeof(t));
    t.length = size * 16; // 长度单位是 bit (像素数 * RGB565的16位)
    t.tx_buffer = color_map;
    
    // 阻塞传输，确保 DMA 发完这块内存
    spi_device_transmit(dev._SPIHandle, &t); 

    // 通知 LVGL 刷新已完成
    lv_disp_flush_ready(drv);
}

/* =========================================================
 * 2. LVGL 心跳 Tick 回调
 * ========================================================= */
static void increase_lvgl_tick(void *arg)
{
    lv_tick_inc(2); // 告诉 LVGL 经过了 2ms
}

/* =========================================================
 * 3. 动态 UI 动画定时器回调
 * ========================================================= */
static lv_obj_t * dynamic_bar;
static lv_obj_t * percentage_label;

static void dynamic_timer_cb(lv_timer_t * timer)
{
    static int32_t val = 0;
    static bool up = true;

    // 进度条往复运动逻辑
    if(up) {
        val += 2;
        if(val >= 100) up = false;
    } else {
        val -= 2;
        if(val <= 0) up = true;
    }

    // 更新进度条和文本 (开启 LV_ANIM_ON 实现平滑过渡)
    lv_bar_set_value(dynamic_bar, val, LV_ANIM_ON);
    lv_label_set_text_fmt(percentage_label, "%ld %%", val);
}

/* =========================================================
 * 4. 构建 LVGL 动态 UI
 * ========================================================= */
void build_lvgl_ui(void)
{
    // 深色背景
    lv_obj_set_style_bg_color(lv_scr_act(), lv_color_hex(0x1a1a1a), 0);

    // 顶部大标题
    lv_obj_t * title = lv_label_create(lv_scr_act());
    lv_label_set_text(title, "ESP32-S3 DMA Engine");
    lv_obj_set_style_text_color(title, lv_color_hex(0x00d2ff), 0); 
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 15);

    // 动态加载圈 (Spinner) - 测试高帧率渲染
    lv_obj_t * spinner = lv_spinner_create(lv_scr_act(), 1000, 60);
    lv_obj_set_size(spinner, 80, 80);
    lv_obj_align(spinner, LV_ALIGN_CENTER, 0, -15);
    lv_obj_set_style_arc_color(spinner, lv_color_hex(0xff0055), LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(spinner, 8, LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(spinner, 8, LV_PART_MAIN);

    // 动态进度条
    dynamic_bar = lv_bar_create(lv_scr_act());
    lv_obj_set_size(dynamic_bar, 180, 15);
    lv_obj_align(dynamic_bar, LV_ALIGN_BOTTOM_MID, 0, -40);
    lv_obj_set_style_bg_color(dynamic_bar, lv_color_hex(0x00ff88), LV_PART_INDICATOR);

    // 百分比文字
    percentage_label = lv_label_create(lv_scr_act());
    lv_label_set_text(percentage_label, "0 %");
    lv_obj_set_style_text_color(percentage_label, lv_color_hex(0xffffff), 0);
    lv_obj_align_to(percentage_label, dynamic_bar, LV_ALIGN_OUT_TOP_MID, 0, -5);

    // 创建 LVGL 定时器，每 20ms 触发一次动画计算 (50 FPS)
    lv_timer_create(dynamic_timer_cb, 20, NULL);
}

/* =========================================================
 * 5. 核心主任务
 * ========================================================= */
void app_main(void)
{
    ESP_LOGI(TAG, "1. 初始化 ST7789 底层驱动...");
    spi_master_init(&dev, CONFIG_MOSI_GPIO, CONFIG_SCLK_GPIO, CONFIG_CS_GPIO, CONFIG_DC_GPIO, CONFIG_RESET_GPIO, CONFIG_BL_GPIO);
    lcdInit(&dev, CONFIG_WIDTH, CONFIG_HEIGHT, 0, 0);

    /* 
     * ⚠️ 【如果文字依旧模糊发虚，请尝试取消下面这行的注释】：
     * 有些屏幕是 IPS 反色面板，发送 0x21 开启反色，或者 0x20 关闭反色，
     * 能够解决底色倒置导致的文字边缘锯齿杂点问题。
     */
    // spi_master_write_command(&dev, 0x21); 

    ESP_LOGI(TAG, "2. 初始化 LVGL 核心...");
    lv_init();

    ESP_LOGI(TAG, "3. 在内部 SRAM 分配支持 DMA 的显示缓冲区...");
    // 高度分配 40 行，占用约 19KB 内部 SRAM
    uint32_t buf_size = CONFIG_WIDTH * 40; 
    lv_color_t *buf1 = heap_caps_malloc(buf_size * sizeof(lv_color_t), MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    assert(buf1 != NULL);

    static lv_disp_draw_buf_t disp_buf;
    lv_disp_draw_buf_init(&disp_buf, buf1, NULL, buf_size);

    ESP_LOGI(TAG, "4. 注册 LVGL 显示驱动...");
    static lv_disp_drv_t disp_drv;
    lv_disp_drv_init(&disp_drv);
    disp_drv.hor_res = CONFIG_WIDTH;
    disp_drv.ver_res = CONFIG_HEIGHT;
    disp_drv.flush_cb = disp_flush_cb;  
    disp_drv.draw_buf = &disp_buf;
    lv_disp_drv_register(&disp_drv);

    ESP_LOGI(TAG, "5. 配置 LVGL 2ms 心跳定时器...");
    const esp_timer_create_args_t lvgl_tick_timer_args = {
        .callback = &increase_lvgl_tick,
        .name = "lvgl_tick"
    };
    esp_timer_handle_t lvgl_tick_timer = NULL;
    esp_timer_create(&lvgl_tick_timer_args, &lvgl_tick_timer);
    esp_timer_start_periodic(lvgl_tick_timer, 2 * 1000); 

    ESP_LOGI(TAG, "6. 构建炫酷动态 UI...");
    build_lvgl_ui();

    ESP_LOGI(TAG, "7. 启动系统事件循环...");
    while (1) {
        // 让 LVGL 处理动画和重绘
        lv_timer_handler();
        // 释放 5ms CPU 时间给 FreeRTOS 系统的其他任务（如看门狗）
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}