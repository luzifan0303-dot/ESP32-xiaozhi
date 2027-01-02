#ifndef BSP_AUDIO_H
#define BSP_AUDIO_H

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 语音 AI 标准参数：16kHz 采样率、16-bit 位深、双声道 I2S（64 KB/s） */
#define BSP_AUDIO_SAMPLE_RATE       16000
#define BSP_AUDIO_BITS_PER_SAMPLE   16
#define BSP_AUDIO_CHANNELS          2
#define BSP_AUDIO_BYTES_PER_SEC     (BSP_AUDIO_SAMPLE_RATE * (BSP_AUDIO_BITS_PER_SAMPLE / 8) * BSP_AUDIO_CHANNELS)

/**
 * @brief 初始化音频子系统（ES8388 I2C 寄存器配置 + ESP32-S3 I2S 全双工通道）
 *
 * @param sample_rate 采样率（推荐 16000）
 * @return esp_err_t ESP_OK 表示成功
 */
esp_err_t bsp_audio_init(uint32_t sample_rate);

/**
 * @brief 设置耳机与喇叭输出音量
 *
 * @param vol_percent 音量百分比（0 ~ 100）
 * @return esp_err_t ESP_OK 表示成功
 */
esp_err_t bsp_audio_set_volume(uint8_t vol_percent);

/**
 * @brief 从麦克风读取一帧 PCM 音频数据（阻塞直到读满或超时）
 *
 * @param buf        目标缓冲区
 * @param len        期望读取字节数（建议为 4 的倍数）
 * @param bytes_read 实际读取到的字节数
 * @param timeout_ms 超时时间（毫秒）
 * @return esp_err_t ESP_OK 表示成功
 */
esp_err_t bsp_audio_read(void *buf, size_t len, size_t *bytes_read, uint32_t timeout_ms);

/**
 * @brief 播放一段完整的 PCM 音频数据（自动开启功放，播完后静音并关闭功放）
 *
 * @param buf        PCM 音频数据指针
 * @param len        数据总字节数
 * @return esp_err_t ESP_OK 表示成功
 */
esp_err_t bsp_audio_play_buffer(const void *buf, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* BSP_AUDIO_H */
