#include <stdio.h>
#include "esp_chip_info.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "bsp_i2c.h"
#include "bsp_led.h"
#include "bsp_xl9555.h"

static const char *TAG = "app_main";

static void print_system_info(void)
{
    esp_chip_info_t chip_info;
    esp_chip_info(&chip_info);

    size_t internal_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    size_t psram_free    = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);

    ESP_LOGI(TAG, "==============================================");
    ESP_LOGI(TAG, "Xiaozhi AI (C) - 阶段 2: I2C 与 XL9555 驱动");
    ESP_LOGI(TAG, "芯片核心数: %d, FreeRTOS 节拍: %d Hz", chip_info.cores, configTICK_RATE_HZ);
    ESP_LOGI(TAG, "内部 RAM 空闲: %u KB, 外部 PSRAM 空闲: %u KB",
             (unsigned)(internal_free / 1024),
             (unsigned)(psram_free / 1024));
    ESP_LOGI(TAG, "==============================================");
}

void app_main(void)
{
    print_system_info();

    /* 1. 初始化 LED 组件（后台任务在 Core 1 运行） */
    ESP_ERROR_CHECK(bsp_led_init());
    bsp_led_set_mode(LED_MODE_SLOW_BLINK);

    /* 2. 初始化共享 I2C 总线并扫描总线上所有在线芯片 */
    ESP_ERROR_CHECK(bsp_i2c_init());
    bsp_i2c_scan();

    /* 3. 初始化 XL9555（配置方向、静音蜂鸣器/功放、启动按键扫描任务） */
    ESP_ERROR_CHECK(bsp_xl9555_init());

    /* 开机短鸣一声提示系统就绪 */
    bsp_xl9555_beep_ms(60);

    ESP_LOGI(TAG, "按键测试就绪：KEY0=慢闪 | KEY1=快闪 | KEY2=常亮 | KEY3=常灭");

    /* 4. 阻塞等待按键队列消息（事件驱动，不占 CPU） */
    QueueHandle_t key_queue = bsp_xl9555_get_key_queue();
    bsp_key_msg_t msg;

    while (1) {
        if (xQueueReceive(key_queue, &msg, portMAX_DELAY) == pdTRUE) {
            if (msg.type != BSP_KEY_EVENT_PRESSED) {
                continue;  /* 本阶段仅响应按下事件，松开事件留给阶段3“按住说话” */
            }

            /* 每次有效按键短鸣 40ms 作为反馈 */
            bsp_xl9555_beep_ms(40);

            switch (msg.key_id) {
            case BSP_KEY_0:
                ESP_LOGI(TAG, "[KEY0 按下] -> LED 切换为慢闪（空闲状态）");
                bsp_led_set_mode(LED_MODE_SLOW_BLINK);
                break;
            case BSP_KEY_1:
                ESP_LOGI(TAG, "[KEY1 按下] -> LED 切换为快闪（思考/联网状态）");
                bsp_led_set_mode(LED_MODE_FAST_BLINK);
                break;
            case BSP_KEY_2:
                ESP_LOGI(TAG, "[KEY2 按下] -> LED 切换为常亮（聆听录音状态）");
                bsp_led_set_mode(LED_MODE_ON);
                break;
            case BSP_KEY_3:
                ESP_LOGI(TAG, "[KEY3 按下] -> LED 切换为常灭（休眠状态）");
                bsp_led_set_mode(LED_MODE_OFF);
                break;
            default:
                break;
            }
        }
    }
}
