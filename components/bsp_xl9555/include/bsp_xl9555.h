#ifndef BSP_XL9555_H
#define BSP_XL9555_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#ifdef __cplusplus
extern "C" {
#endif

/* XL9555 7位 I2C 从机地址（A2=A1=A0=GND -> 0x20） */
#define XL9555_I2C_ADDR         0x20

/* XL9555 16位引脚位掩码定义（严格对应 ATK-DNESP32S3 原理图 U8） */
#define XL9555_PIN_AP_INT       (1U << 0)   /* IO0_0: 输入 */
#define XL9555_PIN_QMA_INT      (1U << 1)   /* IO0_1: 输入 */
#define XL9555_PIN_SPK_EN       (1U << 2)   /* IO0_2: 输出，MD8002A SHUTDOWN（0=开启, 1=关断） */
#define XL9555_PIN_BEEP         (1U << 3)   /* IO0_3: 输出，蜂鸣器（0=响, 1=停） */
#define XL9555_PIN_OV_PWDN      (1U << 4)   /* IO0_4: 输出 */
#define XL9555_PIN_OV_RESET     (1U << 5)   /* IO0_5: 输出 */
#define XL9555_PIN_GBC_LED      (1U << 6)   /* IO0_6: 输出 */
#define XL9555_PIN_GBC_KEY      (1U << 7)   /* IO0_7: 输入 */
#define XL9555_PIN_LCD_BL       (1U << 8)   /* IO1_0: 输出 */
#define XL9555_PIN_CT_RST       (1U << 9)   /* IO1_1: 输出 */
#define XL9555_PIN_SLCD_RST     (1U << 10)  /* IO1_2: 输出 */
#define XL9555_PIN_SLCD_PWR     (1U << 11)  /* IO1_3: 输出 */
#define XL9555_PIN_KEY3         (1U << 12)  /* IO1_4: 输入，低电平按下 */
#define XL9555_PIN_KEY2         (1U << 13)  /* IO1_5: 输入，低电平按下 */
#define XL9555_PIN_KEY1         (1U << 14)  /* IO1_6: 输入，低电平按下 */
#define XL9555_PIN_KEY0         (1U << 15)  /* IO1_7: 输入，低电平按下 */

/**
 * @brief 按键编号
 */
typedef enum {
    BSP_KEY_0 = 0,
    BSP_KEY_1,
    BSP_KEY_2,
    BSP_KEY_3,
    BSP_KEY_MAX
} bsp_key_id_t;

/**
 * @brief 按键事件类型
 */
typedef enum {
    BSP_KEY_EVENT_PRESSED = 0,   /**< 按键按下 */
    BSP_KEY_EVENT_RELEASED,      /**< 按键松开 */
} bsp_key_event_type_t;

/**
 * @brief 上报给应用层的按键消息结构
 */
typedef struct {
    bsp_key_id_t         key_id;
    bsp_key_event_type_t type;
} bsp_key_msg_t;

/**
 * @brief 初始化 XL9555（挂载 I2C 设备、配置方向与安全初始电平、启动按键扫描任务）
 *
 * @return esp_err_t ESP_OK 表示成功
 */
esp_err_t bsp_xl9555_init(void);

/**
 * @brief 写单个 XL9555 输出引脚（线程安全）
 *
 * @param pin_mask 引脚掩码（如 XL9555_PIN_BEEP）
 * @param level    0 输出低电平，1 输出高电平
 * @return esp_err_t ESP_OK 表示成功
 */
esp_err_t bsp_xl9555_write_pin(uint16_t pin_mask, int level);

/**
 * @brief 读取 XL9555 全部 16 位输入引脚电平
 *
 * @param out_val 返回 16 位电平值（bit0=IO0_0 ... bit15=IO1_7）
 * @return esp_err_t ESP_OK 表示成功
 */
esp_err_t bsp_xl9555_read_inputs(uint16_t *out_val);

/**
 * @brief 控制蜂鸣器开关
 *
 * @param on true=鸣响，false=静音
 */
esp_err_t bsp_xl9555_set_beep(bool on);

/**
 * @brief 让蜂鸣器短鸣指定毫秒（阻塞当前调用任务，建议仅用于短提示音如 50~100ms）
 */
void bsp_xl9555_beep_ms(uint32_t duration_ms);

/**
 * @brief 控制板载喇叭功放（MD8002A）使能开关（阶段 3 音频播放时调用）
 *
 * @param enable true=开启喇叭功放，false=关断静音
 */
esp_err_t bsp_xl9555_set_spk_en(bool enable);

/**
 * @brief 获取按键事件队列句柄（供业务任务阻塞等待按键消息）
 */
QueueHandle_t bsp_xl9555_get_key_queue(void);

#ifdef __cplusplus
}
#endif

#endif /* BSP_XL9555_H */
