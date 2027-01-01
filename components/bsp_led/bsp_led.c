#include "bsp_led.h"

#include <stdbool.h>
#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

/* 原理图：VCC3.3 -> R4(510R) -> LED(RED) -> IO1，低电平点亮 */
#define BSP_LED_GPIO          GPIO_NUM_1
#define BSP_LED_LEVEL_ON      0
#define BSP_LED_LEVEL_OFF     1

/* 闪烁半周期（毫秒） */
#define LED_SLOW_PERIOD_MS    500
#define LED_FAST_PERIOD_MS    150

/* FreeRTOS 任务参数 */
#define LED_TASK_STACK_SIZE   3072  /* 栈大小：单位是字节 */
#define LED_TASK_PRIORITY     2     /* 低优先级，不抢占音频和网络 */
#define LED_TASK_CORE_ID      1     /* 固定运行在 Core 1（Core 0 留给 Wi-Fi） */
#define LED_QUEUE_LENGTH      4

static const char *TAG = "bsp_led";

static QueueHandle_t s_led_queue = NULL;
static TaskHandle_t  s_led_task_handle = NULL;

/**
 * @brief 底层写入 LED 开关状态
 */
static inline void led_write_hw(bool on)
{
    gpio_set_level(BSP_LED_GPIO, on ? BSP_LED_LEVEL_ON : BSP_LED_LEVEL_OFF);
}

/**
 * @brief LED 后台控制任务
 *
 * 设计亮点：
 * 利用 xQueueReceive 的超时参数同时实现“等待新指令”与“闪烁定时”：
 * - 无新指令时，阻塞等待不占 CPU，超时后翻转电平；
 * - 收到新指令时，立刻唤醒切换灯效，无需等待当前闪烁周期结束。
 */
static void led_task(void *arg)
{
    (void)arg;
    bsp_led_mode_t current_mode = LED_MODE_OFF;
    bsp_led_mode_t next_mode = LED_MODE_OFF;
    bool led_on = false;

    led_write_hw(false);
    ESP_LOGI(TAG, "LED 任务已启动，运行在 Core %d", xPortGetCoreID());

    while (1) {
        /* 根据当前模式决定队列阻塞等待时间 */
        TickType_t wait_ticks = portMAX_DELAY;
        if (current_mode == LED_MODE_SLOW_BLINK) {
            wait_ticks = pdMS_TO_TICKS(LED_SLOW_PERIOD_MS);
        } else if (current_mode == LED_MODE_FAST_BLINK) {
            wait_ticks = pdMS_TO_TICKS(LED_FAST_PERIOD_MS);
        }

        /* 阻塞等待新模式指令（或者超时返回用于翻转闪烁） */
        if (xQueueReceive(s_led_queue, &next_mode, wait_ticks) == pdTRUE) {
            current_mode = next_mode;

            /* 切换模式后立刻应用初始状态 */
            switch (current_mode) {
            case LED_MODE_OFF:
                led_on = false;
                led_write_hw(false);
                break;
            case LED_MODE_ON:
                led_on = true;
                led_write_hw(true);
                break;
            case LED_MODE_SLOW_BLINK:
            case LED_MODE_FAST_BLINK:
                led_on = true;
                led_write_hw(true);
                break;
            default:
                break;
            }
        } else {
            /* 超时返回：仅闪烁模式会走到这里，执行电平翻转 */
            if (current_mode == LED_MODE_SLOW_BLINK || current_mode == LED_MODE_FAST_BLINK) {
                led_on = !led_on;
                led_write_hw(led_on);
            }
        }
    }
}

esp_err_t bsp_led_init(void)
{
    if (s_led_task_handle != NULL) {
        return ESP_OK;  /* 防止重复初始化 */
    }

    /* 1. 初始化 GPIO1 为推挽输出（先置灭，防上电误闪） */
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << BSP_LED_GPIO),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t ret = gpio_config(&io_conf);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "GPIO1 配置失败: %s", esp_err_to_name(ret));
        return ret;
    }
    led_write_hw(false);

    /* 2. 创建消息队列（存放 bsp_led_mode_t 枚举值） */
    s_led_queue = xQueueCreate(LED_QUEUE_LENGTH, sizeof(bsp_led_mode_t));
    if (s_led_queue == NULL) {
        ESP_LOGE(TAG, "创建 LED 消息队列失败");
        return ESP_ERR_NO_MEM;
    }

    /* 3. 创建后台 LED 控制任务并固定到 Core 1 */
    BaseType_t task_ret = xTaskCreatePinnedToCore(
        led_task,
        "led_task",
        LED_TASK_STACK_SIZE,
        NULL,
        LED_TASK_PRIORITY,
        &s_led_task_handle,
        LED_TASK_CORE_ID
    );
    if (task_ret != pdPASS) {
        vQueueDelete(s_led_queue);
        s_led_queue = NULL;
        ESP_LOGE(TAG, "创建 LED 任务失败");
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "bsp_led 初始化完成 (GPIO%d)", BSP_LED_GPIO);
    return ESP_OK;
}

esp_err_t bsp_led_set_mode(bsp_led_mode_t mode)
{
    if (s_led_queue == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    /* 队列满时等待最多 10ms，避免调用方长时间阻塞 */
    if (xQueueSend(s_led_queue, &mode, pdMS_TO_TICKS(10)) != pdTRUE) {
        ESP_LOGW(TAG, "LED 队列已满，丢弃模式指令: %d", mode);
        return ESP_ERR_TIMEOUT;
    }
    return ESP_OK;
}
