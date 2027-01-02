# 5 - 开发板 5 种存储器底层原理与分工速查

> 适用硬件：正点原子 **ATK-DNESP32S3**（ESP32-S3-WROOM-1-N16R8）

---

## 一、为什么录音不能存在 AT24C02 里？

以语音 AI 最常用的采样参数算一笔账（`16kHz` 采样率、`16-bit` 位深、`2` 声道）：
- 每秒音频数据量：$16000 \times 2\text{ B} \times 2 = 64,000\text{ B/s} \approx 62.5\text{ KB/s}$
- 录 5 秒需要：**320 KB**

而板载 **AT24C02** 的总容量只有 **256 字节（0.25 KB）**：
- 整个芯片塞满只够存 **4 毫秒** 的声音（连一个字的百分之一都不够）！
- 且 EEPROM 每次页写入需要约 `5 ms` 的内部擦写等待，擦写寿命约 10 万次，**完全不能用于实时音频流缓存**。

---

## 二、开发板 5 种存储器全景对比

```mermaid
flowchart LR
    CPU["ESP32-S3 双核 CPU"]
    CPU <-->|"极快 / 掉电丢失"| SRAM["1. 内部 SRAM (~512 KB)<br/>任务栈 / DMA / 高频变量"]
    CPU <-->|"很快 / Octal SPI / 掉电丢失"| PSRAM["2. 外部 PSRAM (8 MB)<br/>录音缓冲 / AI 文本 / 显存"]
    CPU <-->|"读快写慢 / 掉电保存"| FLASH["3. 片外 Flash (16 MB)<br/>固件代码 / NVS / 唤醒词模型"]
    CPU <-->|"慢 / I2C 0x50 / 掉电保存"| EEPROM["4. AT24C02 EEPROM (256 B)<br/>少量掉电配置参数"]
    CPU <-->|"中速 / SPI / 掉电保存"| TF["5. TF 卡 (GB 级)<br/>长期保存 WAV/MP3 文件"]
```

| 存储器 | 容量 | 物理本质 | 掉电保存？ | 读写速度 | 擦写寿命 | 小智 AI 项目中的分工 |
| :--- | :---: | :--- | :---: | :---: | :---: | :--- |
| **1. 内部 SRAM** | ~512 KB | 芯片内置静态 RAM | 否 | 极快（纳秒级） | 无限 | FreeRTOS 任务栈、I2S/Wi-Fi DMA 缓冲区、高频局部变量 |
| **2. 外部 PSRAM** | **8 MB** | 模组内封装的伪静态 RAM（Octal SPI 80MHz） | 否 | 很快（经 Cache 映射） | 无限 | **大块音频录音缓冲（如 320KB）**、HTTP/JSON 大报文、Opus 编码缓冲、LVGL 显存 |
| **3. 片外 Flash** | **16 MB** | NOR Flash（Quad SPI） | **是** | 读快、写慢（需按 4KB 扇区先擦后写） | ~10 万次 | 烧录的程序固件（`.bin`）、**NVS（保存 Wi-Fi 密码/API 配置）**、ESP-SR 语音唤醒词模型权重 |
| **4. AT24C02** | **256 B** | I2C 接口 EEPROM（`0x50`） | **是** | 慢（页写需 5ms） | ~10 万~100 万次 | 传统单片机存几十字节参数用；ESP32 上通常直接用 Flash 里的 **NVS** 替代它 |
| **5. TF 卡** | GB 级 | NAND Flash + 控制器（SPI/SDMMC） | **是** | 中等（MB/s） | 有限（自带磨损均衡） | 需要长期归档保存大量 `.wav`/`.mp3` 音频或日志时使用 |

---

## 三、ESP-IDF 如何在 C 代码里指定申请 PSRAM？

在 ESP32-S3 中，普通 `malloc()` 默认优先从珍贵的内部 SRAM 分配。申请音频、图片、大模型回复等**几十 KB ~ 几 MB 的大内存**时，必须用 `heap_caps_malloc()` 明确指定放到 PSRAM：

```c
#include "esp_heap_caps.h"

/* 1. 明确从外部 8MB PSRAM 申请 320KB 录音缓冲区 */
uint8_t *record_buf = (uint8_t *)heap_caps_malloc(
    320 * 1024,
    MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT
);

/* 2. 查询内部 SRAM 和外部 PSRAM 剩余空闲内存 */
size_t sram_free  = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
size_t psram_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);

/* 3. 用完释放（与普通 malloc 相同） */
free(record_buf);
```

### ⚠️ 重要工程注意事项
1. **前提配置**：必须在 `sdkconfig.defaults`（或 `menuconfig`）中开启：
   ```ini
   CONFIG_SPIRAM=y
   CONFIG_SPIRAM_MODE_OCT=y   # 正点原子 N16R8 模组为 Octal 八线 PSRAM
   CONFIG_SPIRAM_SPEED_80M=y
   ```
2. **不要把 FreeRTOS 任务栈和硬件 DMA 缓冲乱放进 PSRAM**：虽然 ESP32-S3 支持部分 PSRAM DMA，但高频任务栈与默认 I2S DMA 缓冲放在内部 SRAM 最稳定、延迟最低；而大块录音存储数组、HTTP 接收缓冲、JSON 字符串放 PSRAM 是最佳实践。
