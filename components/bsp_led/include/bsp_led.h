#ifndef BSP_LED_H
#define BSP_LED_H

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief LED 工作模式（直接映射后续小智 AI 的系统状态）
 */
typedef enum {
    LED_MODE_OFF = 0,     /**< 常灭：休眠 / 待机 */
    LED_MODE_ON,          /**< 常亮：正在录音 / 聆听 */
    LED_MODE_SLOW_BLINK,  /**< 慢闪（1000ms）：系统正常空闲 */
    LED_MODE_FAST_BLINK,  /**< 快闪（150ms）：配网中 / AI 思考中 */
} bsp_led_mode_t;

/**
 * @brief 初始化板载红色 LED（IO1）并启动后台 FreeRTOS 控制任务
 *
 * @return esp_err_t ESP_OK 表示成功
 */
esp_err_t bsp_led_init(void);

/**
 * @brief 设置 LED 工作模式（线程安全，可在任意 FreeRTOS 任务中调用）
 *
 * @param mode 目标灯效模式
 * @return esp_err_t ESP_OK 表示指令成功入队
 */
esp_err_t bsp_led_set_mode(bsp_led_mode_t mode);

#ifdef __cplusplus
}
#endif

#endif /* BSP_LED_H */
