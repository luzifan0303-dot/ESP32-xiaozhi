# ESP32-xiaozhi（纯 C / ESP-IDF 5.4 / FreeRTOS）

基于 **正点原子 ATK-DNESP32S3（ESP32-S3-WROOM-1）** 与 **ESP-IDF 5.4.1**，使用纯 C 语言 + FreeRTOS 从零搭建类似“小智 AI”的语音对话与大模型交互终端。

---

## 开发路线图（进度看板）

> 图例：![已完成](https://img.shields.io/badge/%E5%B7%B2%E5%AE%8C%E6%88%90-brightgreen) ![进行中](https://img.shields.io/badge/%E8%BF%9B%E8%A1%8C%E4%B8%AD-blue) ![待开始](https://img.shields.io/badge/%E5%BE%85%E5%BC%80%E5%A7%8B-lightgrey)

| 阶段 | 模块名称 | 核心目标 | 当前状态 | 里程碑 Tag |
| :---: | :--- | :--- | :---: | :---: |
| **阶段 1** | **工程搭建与 FreeRTOS 点灯** | `bsp_led` 组件 + 独立任务 + 消息队列控制 4 种状态灯效 | ![已完成](https://img.shields.io/badge/%E5%B7%B2%E5%AE%8C%E6%88%90-brightgreen) | `v0.1-stage1-led` |
| **阶段 2** | **I2C 总线与 XL9555 扩展** | 共享 I2C 互斥锁管理、`KEY0~KEY3` 按键、蜂鸣器 `BEEP`、功放使能 `SPK_EN` | ![已完成](https://img.shields.io/badge/%E5%B7%B2%E5%AE%8C%E6%88%90-brightgreen) | `v0.2-stage2-i2c-xl9555` |
| **阶段 3** | **ES8388 音频录放闭环** | I2S 全双工 + ES8388 编解码 + MD8002A 功放，按键录音并回放 | ![已完成](https://img.shields.io/badge/%E5%B7%B2%E5%AE%8C%E6%88%90-brightgreen) | `v0.3-stage3-audio` |
| **阶段 4** | **Wi-Fi 联网与文本大模型** | Wi-Fi STA 自动重连 + HTTPS + cJSON 串口文本对话 AI | ![进行中](https://img.shields.io/badge/%E8%BF%9B%E8%A1%8C%E4%B8%AD-blue) | `v0.4-stage4-wifi-llm` |
| **阶段 5** | **按键语音对话（最小可用版）** | 按住说话 → STT → LLM → TTS → 喇叭播报完整链路 | ![待开始](https://img.shields.io/badge/%E5%BE%85%E5%BC%80%E5%A7%8B-lightgrey) | `v0.5-stage5-voice-chat` |
| **阶段 6** | **小智级体验升级** | `esp-sr` 本地唤醒词 + VAD 自动断句 + 回声消除 + WebSocket 流式打断 | ![待开始](https://img.shields.io/badge/%E5%BE%85%E5%BC%80%E5%A7%8B-lightgrey) | `v0.6-stage6-xiaozhi-full` |
| **阶段 7** | **SPI 屏幕与交互（可选）** | SPI LCD + LVGL 状态表情与实时字幕显示 | ![待开始](https://img.shields.io/badge/%E5%BE%85%E5%BC%80%E5%A7%8B-lightgrey) | `v0.7-stage7-ui` |

---

## 硬件引脚速查（ATK-DNESP32S3）

- **LED（红）**：`IO1`（低电平点亮）
- **BOOT 按键**：`IO0`（低电平按下）
- **I2C 共享总线**：`SCL = IO42`，`SDA = IO41`
  - `0x20`：XL9555（16 位 IO 扩展：KEY0~3、SPK_EN、BEEP、SLCD 控制）
  - `0x10`：ES8388（音频编解码芯片）
  - `0x50`：AT24C02（EEPROM）
  - `0x1E`：AP3216C（环境光/接近传感器）
  - `0x12`：QMA6100P（三轴加速度计）
- **I2S 音频总线**：`MCLK = IO3`，`SCK = IO46`，`LRCK = IO9`，`SDIN(播) = IO10`，`SDOUT(录) = IO14`
  > ⚠️ 与 RGBLCD 引脚复用，语音开发时不可接 RGB 屏，请使用 SPI 屏。

---

## 目录结构

```text
xiaozhi_c/
├── CMakeLists.txt
├── sdkconfig.defaults        # 固化 ESP32-S3 / 1000Hz FreeRTOS / 16MB Flash / PSRAM
├── docs/                     # 配套图文学习笔记
├── main/                     # 入口与系统状态机
└── components/               # 模块化组件（每阶段新增一个组件）
    ├── bsp_led/              # [阶段1] LED 驱动 + FreeRTOS 后台任务与队列
    ├── bsp_i2c/              # [阶段2] 共享 I2C 主机总线 + 设备扫描
    ├── bsp_xl9555/           # [阶段2] XL9555 16位 IO 扩展 + 按键任务/蜂鸣器/功放开关
    └── bsp_audio/            # [阶段3] ES8388 编解码 + I2S 全双工录放 + 功放防爆音
```

---

## 学习笔记（原理与 RTOS 知识沉淀）

- [1-XL9555：I2C 寻址、16 位 IO 控制与读-改-写位运算](./docs/1-XL9555.md)
- [2-RTOS：FreeRTOS 实战笔记（Part 1：互斥锁 Mutex）](./docs/2-RTOS.md)
- [3-I2S：I2S 全双工原理、时序与 INMP441/ES8388 编码对比](./docs/3-I2S.md)
- [4-ES8388：音频编解码原理、引脚配置、时序与完整信号链路](./docs/4-ES8388.md)
- [5-Memory：开发板 5 种存储器底层原理与分工速查](./docs/5-Memory.md)
