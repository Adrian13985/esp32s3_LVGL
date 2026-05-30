#include <stdio.h>
#include "LED.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"

#define LED_GPIO GPIO_NUM_43
int level = 0;
void LED_init(void)
{
    esp_err_t err;
    gpio_config_t io_conf = {
        .intr_type = GPIO_INTR_DISABLE,
        .mode = GPIO_MODE_OUTPUT,
        .pin_bit_mask = (1ULL << LED_GPIO),
        .pull_down_en = 0,
        .pull_up_en = 1
    };
    err = gpio_config(&io_conf);
    if (err != ESP_OK) {
        printf("Failed to configure GPIO: %s\n", esp_err_to_name(err));
    }
}

void LED_off(void)
{
    gpio_set_level(LED_GPIO, 1);
}

void LED_on(void)
{
    gpio_set_level(LED_GPIO, 0);
}

void LED_toggle(void)
{
    level = !level;
    gpio_set_level(LED_GPIO, level);
}
