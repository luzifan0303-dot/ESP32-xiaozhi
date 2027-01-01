#include <stdio.h>
#include "esp_chip_info.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "bsp_led.h"

static const char *TAG = "app_main";

/**
 * @brief 打印芯片与内存信息（验证 ESP32-S3 双核、FreeRTOS 节拍与 PSRAM 状态）
 */
static void print_system_info(void)
{
    esp_chip_info_t chip_info;
    esp_chip_info(&chip_info);

    size_t internal_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    size_t psram_free    = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);

    ESP_LOGI(TAG, "========================================");
    ESP_LOGI(TAG, "Xiaozhi AI (C) - 阶段 1: FreeRTOS 点灯");
    ESP_LOGI(TAG, "芯片核心数: %d, FreeRTOS 节拍: %d Hz", chip_info.cores, configTICK_RATE_HZ);
    ESP_LOGI(TAG, "app_main 运行核心: Core %d", xPortGetCoreID());
    ESP_LOGI(TAG, "内部 RAM 空闲: %u KB, 外部 PSRAM 空闲: %u KB",
             (unsigned)(internal_free / 1024),
             (unsigned)(psram_free / 1024));
    ESP_LOGI(TAG, "========================================");
}

void app_main(void)
{
    print_system_info();

    /* 初始化 LED 组件（内部自动创建队列与后台 led_task） */
    ESP_ERROR_CHECK(bsp_led_init());

    /*
     * 演示通过 FreeRTOS 队列控制后台任务切换 4 种灯效：
     * app_main 运行在 Core 0，led_task 运行在 Core 1，两者通过队列解耦通信。
     */
    while (1) {
        ESP_LOGI(TAG, "切换灯效 -> 慢闪（模拟：空闲待机）");
        bsp_led_set_mode(LED_MODE_SLOW_BLINK);
        vTaskDelay(pdMS_TO_TICKS(5000));

        ESP_LOGI(TAG, "切换灯效 -> 快闪（模拟：联网/AI思考中）");
        bsp_led_set_mode(LED_MODE_FAST_BLINK);
        vTaskDelay(pdMS_TO_TICKS(5000));

        ESP_LOGI(TAG, "切换灯效 -> 常亮（模拟：正在聆听录音）");
        bsp_led_set_mode(LED_MODE_ON);
        vTaskDelay(pdMS_TO_TICKS(3000));

        ESP_LOGI(TAG, "切换灯效 -> 常灭（模拟：休眠关闭）");
        bsp_led_set_mode(LED_MODE_OFF);
        vTaskDelay(pdMS_TO_TICKS(2000));
    }
}
