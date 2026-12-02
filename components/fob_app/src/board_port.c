/*
 * board_port.c - Fob 模拟的板级初始化
 *
 * demo 阶段完全虚拟：不配置任何 GPIO（按键、LED 都不接）。
 * 按键和电量通过串口命令行注入，指示只打日志。
 */
#include "board_port.h"

#include "board_led.h"
#include "esp_err.h"
#include "esp_log.h"

static const char *TAG = "board_port";

esp_err_t board_port_init(void)
{
    (void)board_led_init();
    ESP_LOGI(TAG, "board ready (virtual, no GPIO)");
    return ESP_OK;
}
