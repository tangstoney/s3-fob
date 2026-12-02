#include "fob_app.h"

#include "app_console.h"
#include "ble_fob.h"
#include "board_port.h"
#include "esp_err.h"
#include "esp_log.h"

static const char *TAG = "fob_app";

esp_err_t fob_app_init(void)
{
    esp_err_t err;

    /* 关掉 NimBLE 每包 notify 的 INFO 日志，保留业务日志 */
    esp_log_level_set("NimBLE", ESP_LOG_WARN);
    /* ble_fob 只保留状态变化（WARN 级别）和 ROM 打印的关键事件 */
    esp_log_level_set("ble_fob", ESP_LOG_WARN);

    err = board_port_init();
    if (err != ESP_OK) {
        return err;
    }

    err = ble_fob_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "ble_fob_init failed: %s", esp_err_to_name(err));
        return err;
    }

    err = app_console_init();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "console init failed: %s", esp_err_to_name(err));
    }

    ESP_LOGI(TAG, "APR fob simulation started");
    return ESP_OK;
}

void fob_app_tick(void)
{
    ble_fob_tick();
}
