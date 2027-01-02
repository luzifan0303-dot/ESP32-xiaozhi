#ifndef BSP_I2C_H
#define BSP_I2C_H

#include "driver/i2c_master.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 原理图：ATK-DNESP32S3 共享 I2C 总线引脚 */
#define BSP_I2C_PORT        I2C_NUM_0
#define BSP_I2C_SCL_GPIO    GPIO_NUM_42
#define BSP_I2C_SDA_GPIO    GPIO_NUM_41
#define BSP_I2C_CLK_HZ      400000  /* 400kHz 快速模式 */

/**
 * @brief 初始化开发板共享 I2C 主机总线（IO42=SCL, IO41=SDA）
 *
 * @return esp_err_t ESP_OK 表示成功
 */
esp_err_t bsp_i2c_init(void);

/**
 * @brief 获取已初始化的 I2C 主机总线句柄（供 XL9555、ES8388 等外设挂载设备使用）
 *
 * @return i2c_master_bus_handle_t 总线句柄，未初始化时返回 NULL
 */
i2c_master_bus_handle_t bsp_i2c_get_bus(void);

/**
 * @brief 扫描 I2C 总线（0x08 ~ 0x77），通过串口打印所有在线外设地址
 */
void bsp_i2c_scan(void);

#ifdef __cplusplus
}
#endif

#endif /* BSP_I2C_H */
