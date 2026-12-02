/*
 * board_led.c - 纯虚拟 LED 指示
 *
 * demo 阶段不用任何 GPIO：业务指示只打印日志，方便在终端里看到
 * “此刻应该闪什么”。移植到真实 N32 板时再换成 PC11 + Q1 驱动红灯。
 */
#include "board_led.h"

#include "esp_log.h"

static const char *TAG = "led";

static const char *name_of(fob_indication_t ind)
{
    switch (ind) {
    case FOB_IND_ARM_OK:
        return "ARM_OK";
    case FOB_IND_DISARM_OK:
        return "DISARM_OK";
    case FOB_IND_PANIC_SENT:
        return "PANIC_SENT";
    case FOB_IND_CLEAR_OK:
        return "CLEAR_OK";
    case FOB_IND_ERR_UNBOUND:
        return "ERR_UNBOUND";
    case FOB_IND_ERR_NO_LINK:
        return "ERR_NO_LINK";
    case FOB_IND_ERR_NO_ACK:
        return "ERR_NO_ACK";
    case FOB_IND_ERR_REJECTED:
        return "ERR_REJECTED";
    case FOB_IND_ERR_INVALID_STATE:
        return "ERR_INVALID_STATE";
    case FOB_IND_PAIRING:
        return "PAIRING";
    case FOB_IND_PAIR_OK:
        return "PAIR_OK";
    case FOB_IND_UNBOUND_OK:
        return "UNBOUND_OK";
    case FOB_IND_LOW_BATTERY:
        return "LOW_BATTERY";
    case FOB_IND_STATE_ARMED:
        return "STATE_ARMED";
    case FOB_IND_STATE_DISARMED:
        return "STATE_DISARMED";
    case FOB_IND_STATE_ALARM:
        return "STATE_ALARM";
    case FOB_IND_NONE:
    default:
        return "NONE";
    }
}

bool board_led_init(void)
{
    ESP_LOGI(TAG, "virtual LED (no GPIO)");
    return true;
}

void board_led_indicate(fob_indication_t ind, uint8_t aux)
{
    (void)aux;
    ESP_LOGI(TAG, "indicate %s", name_of(ind));
}
