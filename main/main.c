/*
 * main.c - 遥控器应用入口
 *
 * 业务核心 fob_core 与平台代码完全解耦：
 *   - components/fob_core：纯 C 状态机
 *   - components/fob_app ：板级 / BLE / 控制台适配
 *   - main               ：只负责 NVS 初始化和 10ms 主循环
 */
#include "esp_err.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "fob_app.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"

static const char *TAG = "s3_fob";

void app_main(void)
{
    esp_err_t err;

    esp_rom_printf("\r\nFOB_APP_ENTER\r\n");
    ESP_LOGI(TAG, "app_main enter");
    err = nvs_flash_init();
    if ((err == ESP_ERR_NVS_NO_FREE_PAGES) ||
        (err == ESP_ERR_NVS_NEW_VERSION_FOUND)) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
    esp_rom_printf("FOB_NVS_OK\r\n");
    ESP_LOGI(TAG, "nvs ok");

    ESP_ERROR_CHECK(fob_app_init());
    esp_rom_printf("FOB_INIT_OK\r\n");
    ESP_LOGI(TAG, "fob started, tick=10ms");

    for (;;) {
        fob_app_tick();
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
