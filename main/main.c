#include <stdbool.h>
#include <stdio.h>
#include "esp_chip_info.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "bsp_audio.h"
#include "bsp_i2c.h"
#include "bsp_led.h"
#include "bsp_xl9555.h"

static const char *TAG = "app_main";

/* 录音缓冲区：16kHz * 16bit * 2声道 = 64 KB/s，5秒约 320 KB（存放在 8MB PSRAM） */
#define RECORD_MAX_SECONDS      5
#define RECORD_BUF_SIZE_PSRAM   (BSP_AUDIO_BYTES_PER_SEC * RECORD_MAX_SECONDS)
#define RECORD_BUF_SIZE_SRAM    (BSP_AUDIO_BYTES_PER_SEC * 1)  /* 无 PSRAM 时降级为 1 秒 */
#define RECORD_CHUNK_BYTES      2048

static void print_system_info(void)
{
    esp_chip_info_t chip_info;
    esp_chip_info(&chip_info);

    size_t internal_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    size_t psram_free    = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);

    ESP_LOGI(TAG, "================================================");
    ESP_LOGI(TAG, "Xiaozhi AI (C) - 阶段 3: ES8388 音频录放闭环");
    ESP_LOGI(TAG, "芯片核心数: %d, FreeRTOS 节拍: %d Hz", chip_info.cores, configTICK_RATE_HZ);
    ESP_LOGI(TAG, "内部 RAM 空闲: %u KB, 外部 PSRAM 空闲: %u KB",
             (unsigned)(internal_free / 1024),
             (unsigned)(psram_free / 1024));
    ESP_LOGI(TAG, "================================================");
}

void app_main(void)
{
    print_system_info();

    /* 1. 初始化 LED、I2C、XL9555 */
    ESP_ERROR_CHECK(bsp_led_init());
    bsp_led_set_mode(LED_MODE_SLOW_BLINK);

    ESP_ERROR_CHECK(bsp_i2c_init());
    bsp_i2c_scan();
    ESP_ERROR_CHECK(bsp_xl9555_init());

    /* 2. 初始化 ES8388 + I2S 全双工（16kHz / 16-bit / Stereo） */
    ESP_ERROR_CHECK(bsp_audio_init(BSP_AUDIO_SAMPLE_RATE));

    /* 3. 在外部 PSRAM 中申请录音缓冲区（失败则降级到内部 SRAM） */
    size_t max_record_bytes = RECORD_BUF_SIZE_PSRAM;
    uint8_t *record_buf = (uint8_t *)heap_caps_malloc(max_record_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (record_buf != NULL) {
        ESP_LOGI(TAG, "录音缓冲区已分配在 PSRAM: %u KB（最长可录 %d 秒）",
                 (unsigned)(max_record_bytes / 1024), RECORD_MAX_SECONDS);
    } else {
        max_record_bytes = RECORD_BUF_SIZE_SRAM;
        record_buf = (uint8_t *)heap_caps_malloc(max_record_bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        ESP_LOGW(TAG, "未检测到 PSRAM，降级在内部 SRAM 分配 %u KB（最长 1 秒）",
                 (unsigned)(max_record_bytes / 1024));
    }
    if (record_buf == NULL) {
        ESP_LOGE(TAG, "录音缓冲区分配失败！");
        return;
    }

    size_t recorded_bytes = 0;
    uint8_t volume = 75;
    bsp_xl9555_beep_ms(60);

    ESP_LOGI(TAG, "操作指南：");
    ESP_LOGI(TAG, "  [按住 KEY0] 录音（松开立即自动回放，最长 %u 秒）",
             (unsigned)(max_record_bytes / BSP_AUDIO_BYTES_PER_SEC));
    ESP_LOGI(TAG, "  [按 KEY1]   重播刚才录下的音频");
    ESP_LOGI(TAG, "  [按 KEY2]   音量 +10%%  |  [按 KEY3] 音量 -10%%");

    QueueHandle_t key_queue = bsp_xl9555_get_key_queue();
    bsp_key_msg_t msg;

    while (1) {
        if (xQueueReceive(key_queue, &msg, portMAX_DELAY) != pdTRUE) {
            continue;
        }

        if (msg.key_id == BSP_KEY_0 && msg.type == BSP_KEY_EVENT_PRESSED) {
            /* ---------- 开始录音 ---------- */
            ESP_LOGI(TAG, ">>> 开始录音（请对着板载 MIC 说话，松开 KEY0 结束）...");
            bsp_led_set_mode(LED_MODE_ON);
            recorded_bytes = 0;

            bool recording = true;
            while (recording && (recorded_bytes + RECORD_CHUNK_BYTES <= max_record_bytes)) {
                size_t got = 0;
                if (bsp_audio_read(record_buf + recorded_bytes, RECORD_CHUNK_BYTES, &got, 200) == ESP_OK) {
                    recorded_bytes += got;
                }

                /* 非阻塞检查是否松开了 KEY0 */
                bsp_key_msg_t check_msg;
                while (xQueueReceive(key_queue, &check_msg, 0) == pdTRUE) {
                    if (check_msg.key_id == BSP_KEY_0 && check_msg.type == BSP_KEY_EVENT_RELEASED) {
                        recording = false;
                    }
                }
            }

            float duration_sec = (float)recorded_bytes / (float)BSP_AUDIO_BYTES_PER_SEC;
            ESP_LOGI(TAG, "<<< 录音结束：共 %u 字节 (约 %.2f 秒)，开始回放...",
                     (unsigned)recorded_bytes, duration_sec);

            /* ---------- 立即回放 ---------- */
            if (recorded_bytes > 0) {
                bsp_led_set_mode(LED_MODE_FAST_BLINK);
                bsp_audio_play_buffer(record_buf, recorded_bytes);
                ESP_LOGI(TAG, "回放完成");
            }
            bsp_led_set_mode(LED_MODE_SLOW_BLINK);
        } else if (msg.key_id == BSP_KEY_1 && msg.type == BSP_KEY_EVENT_PRESSED) {
            if (recorded_bytes == 0) {
                ESP_LOGW(TAG, "尚无录音数据，请先按住 KEY0 录音");
                bsp_xl9555_beep_ms(40);
            } else {
                ESP_LOGI(TAG, "重播音频（%u 字节）...", (unsigned)recorded_bytes);
                bsp_led_set_mode(LED_MODE_FAST_BLINK);
                bsp_audio_play_buffer(record_buf, recorded_bytes);
                bsp_led_set_mode(LED_MODE_SLOW_BLINK);
            }
        } else if (msg.key_id == BSP_KEY_2 && msg.type == BSP_KEY_EVENT_PRESSED) {
            volume = (volume <= 90) ? (volume + 10) : 100;
            bsp_audio_set_volume(volume);
            ESP_LOGI(TAG, "音量调高 -> %u%%", volume);
        } else if (msg.key_id == BSP_KEY_3 && msg.type == BSP_KEY_EVENT_PRESSED) {
            volume = (volume >= 20) ? (volume - 10) : 10;
            bsp_audio_set_volume(volume);
            ESP_LOGI(TAG, "音量调低 -> %u%%", volume);
        }
    }
}
