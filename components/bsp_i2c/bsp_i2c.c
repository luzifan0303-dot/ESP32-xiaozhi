#include "bsp_i2c.h"

#include "esp_log.h"

static const char *TAG = "bsp_i2c";
static i2c_master_bus_handle_t s_i2c_bus = NULL;

esp_err_t bsp_i2c_init(void)
{
    if (s_i2c_bus != NULL) {
        return ESP_OK;  /* 防止重复初始化 */
    }

    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = BSP_I2C_PORT,
        .sda_io_num = BSP_I2C_SDA_GPIO,
        .scl_io_num = BSP_I2C_SCL_GPIO,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,  /* 板载已有 2.2K 上拉，内部上拉同时开启作为辅助 */
    };

    esp_err_t ret = i2c_new_master_bus(&bus_cfg, &s_i2c_bus);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "I2C 总线初始化失败: %s", esp_err_to_name(ret));
        return ret;
    }

    ESP_LOGI(TAG, "I2C 主机总线初始化完成 (SCL=IO%d, SDA=IO%d)",
             BSP_I2C_SCL_GPIO, BSP_I2C_SDA_GPIO);
    return ESP_OK;
}

i2c_master_bus_handle_t bsp_i2c_get_bus(void)
{
    return s_i2c_bus;
}

void bsp_i2c_scan(void)
{
    if (s_i2c_bus == NULL) {
        ESP_LOGE(TAG, "I2C 总线未初始化，无法扫描");
        return;
    }

    ESP_LOGI(TAG, "开始扫描 I2C 总线设备...");
    int found = 0;

    for (uint16_t addr = 0x08; addr <= 0x77; addr++) {
        if (i2c_master_probe(s_i2c_bus, addr, 50) == ESP_OK) {
            const char *name = "未知外设";
            if (addr == 0x10) {
                name = "ES8388 (音频编解码)";
            } else if (addr == 0x12) {
                name = "QMA6100P (三轴加速度)";
            } else if (addr == 0x1E) {
                name = "AP3216C (光感/接近)";
            } else if (addr == 0x20) {
                name = "XL9555 (16位IO扩展)";
            } else if (addr == 0x50) {
                name = "AT24C02 (EEPROM)";
            }
            ESP_LOGI(TAG, "  -> 发现设备: 0x%02X  [%s]", addr, name);
            found++;
        }
    }

    ESP_LOGI(TAG, "I2C 总线扫描完成，共发现 %d 个在线外设", found);
}
