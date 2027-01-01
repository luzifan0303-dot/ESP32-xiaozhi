# 2 - FreeRTOS 实战笔记（ESP32-S3）

> 面向从裸机转向 RTOS 的嵌入式 C 工程师，结合 `ESP32-xiaozhi` 真实代码持续更新。

---

## Part 1：互斥锁（Mutex）

### 1. 一句话理解互斥锁
**互斥锁（Mutex = Mutual Exclusion）就是“单人卫生间的门锁”**——用来保护**多个任务都会同时访问的共享资源**（如全局变量 `s_output_cache`、共享 I2C 总线、串口日志等），保证**同一时刻只允许 1 个任务操作它**。

---

### 2. 为什么光靠“线程 + 优先级”不够？——没有锁的翻车现场

假设 `s_output_cache` 初始值为 `0111 1100`（`bit3=1` 蜂鸣器静音，`bit2=1` 功放关断）：
- **任务 A（按键任务，低优先级）**：想让蜂鸣器响（把 `bit3` 改为 `0`）。
- **任务 B（音频任务，高优先级）**：想打开喇叭功放（把 `bit2` 改为 `0`）。

如果没有互斥锁，一旦高优先级的任务 B 在任务 A“读完缓存、还没写回”的那一微秒抢占 CPU，就会发生 **竞态条件（Race Condition）**：

```mermaid
sequenceDiagram
    participant TaskA as 任务A (按键/低优先级)
    participant Cache as s_output_cache (共享缓存)
    participant TaskB as 任务B (音频/高优先级)

    Note over Cache: 初始值: 0111 1100 (蜂鸣器停, 功放关)
    TaskA->>Cache: 1. 读取旧值 0111 1100
    Note over TaskA: 算出 0111 0100 (准备响蜂鸣器)<br/>⚠️ 尚未写回，突然被任务B抢占！
    TaskB->>Cache: 2. 读取旧值 0111 1100
    Note over TaskB: 算出 0111 1000 (打开功放)
    TaskB->>Cache: 3. 写入 0111 1000 并更新芯片 ✅
    Note over TaskA: 4. 任务A恢复执行，把手里过时的<br/>0111 0100 写回芯片！
    TaskA->>Cache: 覆盖为 0111 0100 ❌
    Note over Cache: 惨剧：功放 bit2 被莫名其妙覆盖回 1 (关掉了)！
```

---

### 3. 加上互斥锁之后是如何保护的？

给共享资源配一把锁 `s_xl_mutex`，任何任务读写前必须先 **拿锁 (`Take`)**，用完立刻 **还锁 (`Give`)**：

```mermaid
sequenceDiagram
    participant TaskA as 任务A (按键/低优先级)
    participant Mutex as 互斥锁 s_xl_mutex
    participant Cache as s_output_cache
    participant TaskB as 任务B (音频/高优先级)

    Note over Cache: 初始值: 0111 1100
    TaskA->>Mutex: 1. xSemaphoreTake() 拿锁成功 🔒
    TaskA->>Cache: 2. 读 0111 1100 → 改 bit3=0
    TaskB->>Mutex: 3. 尝试拿锁 xSemaphoreTake()
    Note over TaskB: 锁被占用！任务B自动原地阻塞排队<br/>(不占CPU，等待唤醒)
    TaskA->>Cache: 4. 写入 0111 0100 并更新芯片 ✅
    TaskA->>Mutex: 5. xSemaphoreGive() 还锁 🔓
    Mutex-->>TaskB: 6. 立刻唤醒任务B，拿锁成功 🔒
    TaskB->>Cache: 7. 读到最新值 0111 0100 → 改 bit2=0
    TaskB->>Cache: 8. 写入 0111 0000 并更新芯片 ✅
    TaskB->>Mutex: 9. xSemaphoreGive() 还锁 🔓
    Note over Cache: 最终结果: 0111 0000 (蜂鸣器响 + 功放开，互不干扰！)
```

> **额外加分特性（优先级继承）**：FreeRTOS 的互斥锁内置**优先级继承**机制——当高优先级任务 B 在等低优先级任务 A 还锁时，系统会临时把任务 A 的优先级拔高到和 B 一样，防止中等优先级任务插队导致 B 迟迟拿不到锁（避免“优先级反转”）。

---

### 4. 核心 API 速查（纯 C / FreeRTOS）

所需头文件：
```c
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
```

| 步骤 | 函数调用 | 说明 |
| :--- | :--- | :--- |
| **1. 定义句柄** | `static SemaphoreHandle_t s_mutex = NULL;` | 互斥锁句柄（本质是特殊信号量） |
| **2. 创建锁** | `s_mutex = xSemaphoreCreateMutex();` | 初始化时调用一次，返回 `NULL` 表示内存不足 |
| **3. 拿锁（进门）** | `xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100))` | 返回 `pdTRUE` 表示拿锁成功；超过 100ms 没拿到返回 `pdFALSE` |
| **4. 还锁（出门）** | `xSemaphoreGive(s_mutex);` | 释放锁，唤醒正在排队的最高优先级任务 |

---

### 5. 新手避坑 3 条铁律

```mermaid
flowchart TD
    S["调用 xSemaphoreTake 拿锁"] --> OK{"是否拿锁成功?"}
    OK -- "失败 (超时)" --> RET["直接返回错误，不操作共享资源"]
    OK -- "成功" --> WORK["执行临界区代码<br/>(尽量简短，绝不 vTaskDelay 久睡)"]
    WORK --> GIVE["所有分支最终必须执行<br/>xSemaphoreGive 还锁！"]
```

1. **有拿必有还（防死锁）**：`Take` 和 `Give` 必须严格成对；如果中间判断出错要提前 `return`，**一定先 `Give` 再 `return`**，否则锁永远不释放，所有等待的任务都会卡死。
2. **锁内动作要极短**：只包住必须保护的几行读写代码，**不要拿着锁去 `vTaskDelay(1000)`**，也不要在锁里做耗时的网络请求。
3. **中断（ISR）中禁止使用互斥锁**：硬件中断函数不能阻塞等待，也不能参与优先级继承，因此互斥锁只能在普通 FreeRTOS 任务中使用。

---

### 6. 顺便区分：什么时候用“队列”，什么时候用“互斥锁”？

| 对比维度 | 队列 (`Queue`) | 互斥锁 (`Mutex`) |
| :--- | :--- | :--- |
| **核心用途** | **传数据 / 发通知**（任务 A 告诉任务 B 干什么） | **抢资源 / 防踩踏**（多个任务共用同一份硬件或变量） |
| **本项目实例** | `bsp_led` 用队列接收灯效切换指令；`bsp_xl9555` 用队列上报按键事件 | `bsp_xl9555` 用互斥锁保护 `s_output_cache` 读-改-写 |
| **记忆口诀** | 队列像**邮筒**（解耦通信） | 互斥锁像**卫生间门锁**（独占保护） |
