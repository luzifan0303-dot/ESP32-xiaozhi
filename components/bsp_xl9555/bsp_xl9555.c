#include "bsp_xl9555.h"

#include "bsp_i2c.h"
#include "esp_log.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

/* XL9555 内部寄存器地址 */
#define XL9555_REG_INPUT_PORT0      0x00  /* 读 Port0 (IO0_0~IO0_7)，连续读 2 字节可得 Port0+Port1 */
#define XL9555_REG_OUTPUT_PORT0     0x02  /* 写 Port0，连续写 2 字节可设 Port0+Port1 */
#define XL9555_REG_CONFIG_PORT0     0x06  /* 方向配置：1=输入，0=输出 */

/*
 * 初始方向配置（1=输入，0=输出）：
 * Port0: IO0_0(AP_INT)=1, IO0_1(QMA_INT)=1, IO0_2(SPK_EN)=0, IO0_3(BEEP)=0,
 *        IO0_4(OV_PWDN)=0, IO0_5(OV_RESET)=0, IO0_6(GBC_LED)=0, IO0_7(GBC_KEY)=1  -> 0x83
 * Port1: IO1_0(LCD_BL)=0, IO1_1(CT_RST)=0, IO1_2(SLCD_RST)=0, IO1_3(SLCD_PWR)=0,
 *        IO1_4~IO1_7(KEY3~KEY0)=1111                                             -> 0xF0
 */
#define XL9555_CONFIG_INIT_VAL      0xF083U

/*
 * 安全初始输出电平：
 * - SPK_EN(bit2)=1 (关断功放，防底噪)
 * - BEEP(bit3)=1   (关闭蜂鸣器，防上电异响)
 * - LCD_BL(bit8)=0, SLCD_PWR(bit11)=0 (默认关闭屏幕背光与电源)
 */
#define XL9555_OUTPUT_INIT_VAL      0xF67CU

/* FreeRTOS 按键扫描任务参数 */
#define KEY_TASK_STACK_SIZE         3072
#define KEY_TASK_PRIORITY           3
#define KEY_TASK_CORE_ID            1
#define KEY_SCAN_PERIOD_MS          20   /* 20ms 扫描兼作硬件消抖 */
#define KEY_QUEUE_LENGTH            8

static const char *TAG = "bsp_xl9555";

static i2c_master_dev_handle_t s_xl_dev = NULL;
static SemaphoreHandle_t       s_xl_mutex = NULL;
static QueueHandle_t           s_key_queue = NULL;
static TaskHandle_t            s_key_task_handle = NULL;
static uint16_t                s_output_cache = XL9555_OUTPUT_INIT_VAL;

/**
 * @brief 向 XL9555 连续写入 2 字节寄存器（Port0 低字节 + Port1 高字节）
 */
static esp_err_t xl9555_write_reg16(uint8_t reg, uint16_t val)
{
    uint8_t tx_buf[3] = {
        reg,
        (uint8_t)(val & 0xFFU),
        (uint8_t)((val >> 8) & 0xFFU),
    };
    return i2c_master_transmit(s_xl_dev, tx_buf, sizeof(tx_buf), 100);
}

/**
 * @brief 从 XL9555 连续读取 2 字节寄存器（Port0 低字节 + Port1 高字节）
 */
static esp_err_t xl9555_read_reg16(uint8_t reg, uint16_t *out_val)
{
    uint8_t rx_buf[2] = {0};
    esp_err_t ret = i2c_master_transmit_receive(s_xl_dev, &reg, 1, rx_buf, sizeof(rx_buf), 100);
    if (ret == ESP_OK) {
        *out_val = (uint16_t)rx_buf[0] | ((uint16_t)rx_buf[1] << 8);
    }
    return ret;
}

/**
 * @brief FreeRTOS 按键扫描与消抖任务（每 20ms 读取一次 KEY0~KEY3）
 */
static void key_scan_task(void *arg)
{
    (void)arg;
    static const uint16_t key_masks[BSP_KEY_MAX] = {
        XL9555_PIN_KEY0,
        XL9555_PIN_KEY1,
        XL9555_PIN_KEY2,
        XL9555_PIN_KEY3,
    };

    /* 记录每个按键上次采样值与确认后的稳定状态（false=松开，true=按下） */
    bool last_raw[BSP_KEY_MAX] = {false};
    bool stable_pressed[BSP_KEY_MAX] = {false};

    ESP_LOGI(TAG, "按键扫描任务已启动，运行在 Core %d", xPortGetCoreID());

    while (1) {
        uint16_t inputs = 0xFFFFU;
        if (bsp_xl9555_read_inputs(&inputs) == ESP_OK) {
            for (int i = 0; i < BSP_KEY_MAX; i++) {
                /* 按键按下时接地为低电平 0 */
                bool raw_pressed = ((inputs & key_masks[i]) == 0);

                /* 连续两次（间隔 20ms）采样一致，才确认状态变化（消抖） */
                if (raw_pressed == last_raw[i] && raw_pressed != stable_pressed[i]) {
                    stable_pressed[i] = raw_pressed;

                    bsp_key_msg_t msg = {
                        .key_id = (bsp_key_id_t)i,
                        .type = raw_pressed ? BSP_KEY_EVENT_PRESSED : BSP_KEY_EVENT_RELEASED,
                    };
                    xQueueSend(s_key_queue, &msg, 0);
                }
                last_raw[i] = raw_pressed;
            }
        }

        vTaskDelay(pdMS_TO_TICKS(KEY_SCAN_PERIOD_MS));
    }
}

esp_err_t bsp_xl9555_init(void)
{
    if (s_xl_dev != NULL) {
        return ESP_OK;
    }

    i2c_master_bus_handle_t bus = bsp_i2c_get_bus();
    if (bus == NULL) {
        ESP_LOGE(TAG, "请先调用 bsp_i2c_init() 初始化 I2C 总线");
        return ESP_ERR_INVALID_STATE;
    }

    /* 1. 创建互斥锁，保护 s_output_cache 的“读-改-写”原子性 */
    s_xl_mutex = xSemaphoreCreateMutex();
    if (s_xl_mutex == NULL) {
        return ESP_ERR_NO_MEM;
    }

    /* 2. 在共享 I2C 总线上挂载 XL9555（地址 0x20） */
    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = XL9555_I2C_ADDR,
        .scl_speed_hz = BSP_I2C_CLK_HZ,
    };
    esp_err_t ret = i2c_master_bus_add_device(bus, &dev_cfg, &s_xl_dev);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "挂载 XL9555(0x%02X) 失败: %s", XL9555_I2C_ADDR, esp_err_to_name(ret));
        return ret;
    }

    /* 3. 先写安全初始输出电平，再配方向寄存器（防止切输出瞬间蜂鸣器误响） */
    s_output_cache = XL9555_OUTPUT_INIT_VAL;
    ret = xl9555_write_reg16(XL9555_REG_OUTPUT_PORT0, s_output_cache);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "XL9555 写初始输出失败: %s", esp_err_to_name(ret));
        return ret;
    }

    ret = xl9555_write_reg16(XL9555_REG_CONFIG_PORT0, XL9555_CONFIG_INIT_VAL);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "XL9555 写方向寄存器失败: %s", esp_err_to_name(ret));
        return ret;
    }

    /* 4. 创建按键事件队列和后台按键扫描任务 */
    s_key_queue = xQueueCreate(KEY_QUEUE_LENGTH, sizeof(bsp_key_msg_t));
    if (s_key_queue == NULL) {
        return ESP_ERR_NO_MEM;
    }

    BaseType_t task_ret = xTaskCreatePinnedToCore(
        key_scan_task,
        "key_scan_task",
        KEY_TASK_STACK_SIZE,
        NULL,
        KEY_TASK_PRIORITY,
        &s_key_task_handle,
        KEY_TASK_CORE_ID
    );
    if (task_ret != pdPASS) {
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "XL9555 初始化完成 (0x%02X)，已默认关闭蜂鸣器与喇叭功放", XL9555_I2C_ADDR);
    return ESP_OK;
}

esp_err_t bsp_xl9555_write_pin(uint16_t pin_mask, int level)
{
    if (s_xl_dev == NULL || s_xl_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    if (xSemaphoreTake(s_xl_mutex, pdMS_TO_TICKS(100)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }

    uint16_t next_val = s_output_cache;
    if (level) {
        next_val |= pin_mask;
    } else {
        next_val &= ~pin_mask;
    }

    esp_err_t ret = xl9555_write_reg16(XL9555_REG_OUTPUT_PORT0, next_val);
    if (ret == ESP_OK) {
        s_output_cache = next_val;
    }

    xSemaphoreGive(s_xl_mutex);
    return ret;
}

esp_err_t bsp_xl9555_read_inputs(uint16_t *out_val)
{
    if (s_xl_dev == NULL || out_val == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    return xl9555_read_reg16(XL9555_REG_INPUT_PORT0, out_val);
}

esp_err_t bsp_xl9555_set_beep(bool on)
{
    /* 原理图：PNP 三极管 8550 驱动，低电平(0)导通发声，高电平(1)截止静音 */
    return bsp_xl9555_write_pin(XL9555_PIN_BEEP, on ? 0 : 1);
}

void bsp_xl9555_beep_ms(uint32_t duration_ms)
{
    bsp_xl9555_set_beep(true);
    vTaskDelay(pdMS_TO_TICKS(duration_ms));
    bsp_xl9555_set_beep(false);
}

esp_err_t bsp_xl9555_set_spk_en(bool enable)
{
    /* 原理图：MD8002A SHUTDOWN 脚，低电平(0)正常工作，高电平(1)关断静音 */
    return bsp_xl9555_write_pin(XL9555_PIN_SPK_EN, enable ? 0 : 1);
}

QueueHandle_t bsp_xl9555_get_key_queue(void)
{
    return s_key_queue;
}
