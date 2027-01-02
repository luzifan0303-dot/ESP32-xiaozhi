#include "bsp_audio.h"

#include <string.h>
#include "bsp_i2c.h"
#include "bsp_xl9555.h"
#include "driver/i2s_std.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/* ES8388 7位 I2C 从机地址（原理图 U7: CE 接地 -> 0x10） */
#define ES8388_I2C_ADDR         0x10

/*
 * 原理图 I2S 引脚定义（特别注意方向！）：
 * 原理图上的 I2S_SDIN / I2S_SDOUT 是站在 ES8388 芯片视角命名的：
 * - ESP32 输出播放 (DOUT) -> 接 ES8388 的 DSDIN (原理图网络名 I2S_SDIN  = IO10)
 * - ESP32 输入录音 (DIN)  -> 接 ES8388 的 ASDOUT(原理图网络名 I2S_SDOUT = IO14)
 */
#define BSP_I2S_MCLK_GPIO       GPIO_NUM_3
#define BSP_I2S_BCLK_GPIO       GPIO_NUM_46
#define BSP_I2S_WS_GPIO         GPIO_NUM_9
#define BSP_I2S_DOUT_GPIO       GPIO_NUM_10
#define BSP_I2S_DIN_GPIO        GPIO_NUM_14

/* ES8388 常用寄存器地址 */
#define ES8388_REG_CONTROL1     0x00
#define ES8388_REG_CONTROL2     0x01
#define ES8388_REG_CHIPPOWER    0x02
#define ES8388_REG_ADCPOWER     0x03
#define ES8388_REG_DACPOWER     0x04
#define ES8388_REG_MASTERMODE   0x08
#define ES8388_REG_ADCCONTROL1  0x09
#define ES8388_REG_ADCCONTROL2  0x0A
#define ES8388_REG_ADCCONTROL3  0x0B
#define ES8388_REG_ADCCONTROL4  0x0C
#define ES8388_REG_ADCCONTROL5  0x0D
#define ES8388_REG_ADCCONTROL8  0x10
#define ES8388_REG_ADCCONTROL9  0x11
#define ES8388_REG_DACCONTROL1  0x17
#define ES8388_REG_DACCONTROL2  0x18
#define ES8388_REG_DACCONTROL3  0x19
#define ES8388_REG_DACCONTROL4  0x1A
#define ES8388_REG_DACCONTROL5  0x1B
#define ES8388_REG_DACCONTROL17 0x27
#define ES8388_REG_DACCONTROL20 0x2A
#define ES8388_REG_DACCONTROL21 0x2B
#define ES8388_REG_DACCONTROL23 0x2D
#define ES8388_REG_LOUT1VOL     0x2E
#define ES8388_REG_ROUT1VOL     0x2F
#define ES8388_REG_LOUT2VOL     0x30
#define ES8388_REG_ROUT2VOL     0x31

static const char *TAG = "bsp_audio";

static i2c_master_dev_handle_t s_es8388_dev = NULL;
static i2s_chan_handle_t       s_tx_handle  = NULL;
static i2s_chan_handle_t       s_rx_handle  = NULL;

/**
 * @brief 向 ES8388 写入单个 8 位寄存器
 */
static esp_err_t es8388_write_reg(uint8_t reg, uint8_t val)
{
    uint8_t tx[2] = { reg, val };
    return i2c_master_transmit(s_es8388_dev, tx, sizeof(tx), 100);
}

/**
 * @brief 配置 ES8388 内部编解码寄存器（16-bit 飞利浦 I2S，从机模式，LIN1/RIN1 麦输入，耳机+喇叭同时输出）
 */
static esp_err_t es8388_config_registers(void)
{
    esp_err_t ret = ESP_OK;

    /* 1. 设为从机模式（由 ESP32-S3 提供 MCLK/BCLK/LRCK），并先关闭内核电源以便配置 */
    ret |= es8388_write_reg(ES8388_REG_MASTERMODE, 0x00);
    ret |= es8388_write_reg(ES8388_REG_CHIPPOWER,  0xF3);

    /* 2. 配置共享 LRCK 与模拟偏置参考电压 */
    ret |= es8388_write_reg(ES8388_REG_DACCONTROL21, 0x80);
    ret |= es8388_write_reg(ES8388_REG_CONTROL1,     0x05);
    ret |= es8388_write_reg(ES8388_REG_CONTROL2,     0x40);

    /* 3. 开启 ADC 电源与 DAC 电源（0x3C = 同时使能 LOUT1/ROUT1 耳机与 LOUT2/ROUT2 喇叭） */
    ret |= es8388_write_reg(ES8388_REG_ADCPOWER,   0x00);
    ret |= es8388_write_reg(ES8388_REG_DACPOWER,   0x3C);

    /* 4. 配置 ADC（录音链路）：PGA +24dB、LIN1/RIN1 输入、16-bit Philips I2S、256Fs */
    ret |= es8388_write_reg(ES8388_REG_ADCCONTROL1, 0x88);
    ret |= es8388_write_reg(ES8388_REG_ADCCONTROL2, 0x00);
    ret |= es8388_write_reg(ES8388_REG_ADCCONTROL3, 0x02);
    ret |= es8388_write_reg(ES8388_REG_ADCCONTROL4, 0x0C);
    ret |= es8388_write_reg(ES8388_REG_ADCCONTROL5, 0x02);
    ret |= es8388_write_reg(ES8388_REG_ADCCONTROL8, 0x00);  /* 左声道 0dB 数字衰减 */
    ret |= es8388_write_reg(ES8388_REG_ADCCONTROL9, 0x00);  /* 右声道 0dB 数字衰减 */

    /* 5. 配置 DAC（放音链路）：16-bit Philips I2S、256Fs、取消静音、开启左右混音器 */
    ret |= es8388_write_reg(ES8388_REG_DACCONTROL1,  0x18);
    ret |= es8388_write_reg(ES8388_REG_DACCONTROL2,  0x02);
    ret |= es8388_write_reg(ES8388_REG_DACCONTROL3,  0x00);
    ret |= es8388_write_reg(ES8388_REG_DACCONTROL4,  0x00);
    ret |= es8388_write_reg(ES8388_REG_DACCONTROL5,  0x00);
    ret |= es8388_write_reg(ES8388_REG_DACCONTROL17, 0xB8);
    ret |= es8388_write_reg(ES8388_REG_DACCONTROL20, 0xB8);
    ret |= es8388_write_reg(ES8388_REG_DACCONTROL23, 0x00);

    /* 6. 启动芯片全部状态机 */
    ret |= es8388_write_reg(ES8388_REG_CHIPPOWER, 0x00);

    return ret;
}

esp_err_t bsp_audio_init(uint32_t sample_rate)
{
    if (s_tx_handle != NULL && s_rx_handle != NULL) {
        return ESP_OK;
    }

    i2c_master_bus_handle_t bus = bsp_i2c_get_bus();
    if (bus == NULL) {
        ESP_LOGE(TAG, "请先调用 bsp_i2c_init() 初始化 I2C 总线");
        return ESP_ERR_INVALID_STATE;
    }

    /* 1. 挂载 ES8388 I2C 控制设备（0x10） */
    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = ES8388_I2C_ADDR,
        .scl_speed_hz    = BSP_I2C_CLK_HZ,
    };
    esp_err_t ret = i2c_master_bus_add_device(bus, &dev_cfg, &s_es8388_dev);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "挂载 ES8388(0x%02X) 失败: %s", ES8388_I2C_ADDR, esp_err_to_name(ret));
        return ret;
    }

    /* 2. 初始化 ESP32-S3 I2S_NUM_0 全双工通道（同时传 &s_tx_handle 和 &s_rx_handle） */
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan_cfg.auto_clear = true;  /* 无数据发送时自动清零 DMA，防止喇叭发出“嗡嗡”长音 */

    ret = i2s_new_channel(&chan_cfg, &s_tx_handle, &s_rx_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "创建 I2S 全双工通道失败: %s", esp_err_to_name(ret));
        return ret;
    }

    i2s_std_config_t std_cfg = {
        .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(sample_rate),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = BSP_I2S_MCLK_GPIO,
            .bclk = BSP_I2S_BCLK_GPIO,
            .ws   = BSP_I2S_WS_GPIO,
            .dout = BSP_I2S_DOUT_GPIO,
            .din  = BSP_I2S_DIN_GPIO,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv   = false,
            },
        },
    };
    std_cfg.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;

    ret = i2s_channel_init_std_mode(s_tx_handle, &std_cfg);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "初始化 I2S TX 模式失败: %s", esp_err_to_name(ret));
        return ret;
    }

    ret = i2s_channel_init_std_mode(s_rx_handle, &std_cfg);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "初始化 I2S RX 模式失败: %s", esp_err_to_name(ret));
        return ret;
    }

    /* 3. 启动 I2S 时钟（先让 ESP32 输出 MCLK，再配 ES8388 寄存器更稳定） */
    ESP_ERROR_CHECK(i2s_channel_enable(s_tx_handle));
    ESP_ERROR_CHECK(i2s_channel_enable(s_rx_handle));

    /* 4. 配置 ES8388 寄存器并设默认音量 75% */
    ret = es8388_config_registers();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "ES8388 寄存器配置失败");
        return ret;
    }
    bsp_audio_set_volume(75);

    /* 默认关闭功放，仅在播放时打开以消除待机底噪 */
    bsp_xl9555_set_spk_en(false);

    ESP_LOGI(TAG, "ES8388 + I2S 全双工初始化完成 (%lu Hz, 16-bit, Stereo)", (unsigned long)sample_rate);
    return ESP_OK;
}

esp_err_t bsp_audio_set_volume(uint8_t vol_percent)
{
    if (s_es8388_dev == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (vol_percent > 100) {
        vol_percent = 100;
    }

    /* ES8388 模拟输出音量范围：0x00(-45dB) ~ 0x21(+4.5dB)，共 33 级 */
    uint8_t reg_val = (uint8_t)((vol_percent * 33) / 100);

    esp_err_t ret = ESP_OK;
    ret |= es8388_write_reg(ES8388_REG_LOUT1VOL, reg_val);
    ret |= es8388_write_reg(ES8388_REG_ROUT1VOL, reg_val);
    ret |= es8388_write_reg(ES8388_REG_LOUT2VOL, reg_val);
    ret |= es8388_write_reg(ES8388_REG_ROUT2VOL, reg_val);
    return ret;
}

esp_err_t bsp_audio_read(void *buf, size_t len, size_t *bytes_read, uint32_t timeout_ms)
{
    if (s_rx_handle == NULL || buf == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    return i2s_channel_read(s_rx_handle, buf, len, bytes_read, pdMS_TO_TICKS(timeout_ms));
}

esp_err_t bsp_audio_play_buffer(const void *buf, size_t len)
{
    if (s_tx_handle == NULL || buf == NULL || len == 0) {
        return ESP_ERR_INVALID_ARG;
    }

    /* 打开 MD8002A 功放并稍等 20ms 让偏置电容稳定，减少 POP 爆音 */
    bsp_xl9555_set_spk_en(true);
    vTaskDelay(pdMS_TO_TICKS(20));

    const uint8_t *ptr = (const uint8_t *)buf;
    size_t remaining = len;
    while (remaining > 0) {
        size_t chunk = (remaining > 4096) ? 4096 : remaining;
        size_t written = 0;
        esp_err_t ret = i2s_channel_write(s_tx_handle, ptr, chunk, &written, pdMS_TO_TICKS(500));
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "I2S 播放写入失败: %s", esp_err_to_name(ret));
            break;
        }
        ptr += written;
        remaining -= written;
    }

    /* 追加一小段静音刷新 DMA，然后关断功放 */
    uint8_t silence[512] = {0};
    size_t written = 0;
    i2s_channel_write(s_tx_handle, silence, sizeof(silence), &written, pdMS_TO_TICKS(100));
    vTaskDelay(pdMS_TO_TICKS(30));
    bsp_xl9555_set_spk_en(false);

    return ESP_OK;
}
