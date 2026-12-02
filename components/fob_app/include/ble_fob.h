/*
 * ble_fob.h - APR Fob 模拟端（ESP32-S3）
 *
 * 角色：BLE peripheral / GATT server
 *   Service 0xFFF0
 *     0xFFF1 Notify  (Fob -> Hub)
 *     0xFFF2 Write   (Hub -> Fob)
 * 链路：每个 BLE 包是 A6，data 里是 A5 逻辑帧
 * 命令：cmd0 身份、cmd3 凭证、cmd4 读 DP、cmd5 写 DP、cmd6 上报
 * DP：见 rd91 fob-smoke-protocol.md 的 Fob 表（product_id fob000）
 */
#ifndef BLE_FOB_H
#define BLE_FOB_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FOB_PRODUCT_ID "fob000"
#define FOB_CUSTOMER_ID "DD0000"
#define FOB_PLATFORM 0x01u
#define FOB_FW_MAJOR 0x00u
#define FOB_FW_MINOR 0x00u
#define FOB_FW_PATCH 0x01u
#define FOB_STATE 0x02u /* 已配网 */
#define FOB_OTA_STATE 0x00u

/* 模拟端状态，供命令行显示 */
typedef struct {
    uint8_t batt_level; /* 0 满 / 1 良好 / 2 低 */
    uint8_t link_state; /* 0 未连 Hub / 1 已连 Hub */
    uint8_t btn_event;  /* 最近按键 1~5，0=无 */
    uint8_t arm_state;  /* 0 撤防 / 1 布防（Hub 下发后） */
    uint8_t fw[3];
    bool connected;
    bool authed;
    bool subscribed;
    char name[18];
} fob_state_t;

esp_err_t ble_fob_init(void);

/* 10ms 周期调用：周期上报、20s 未 cmd0 断链、重组超时 */
void ble_fob_tick(void);

/* 命令行模拟接口 */
void ble_fob_set_batt(uint8_t level);
void ble_fob_sim_btn(uint8_t key);
void ble_fob_set_link(uint8_t state);
void ble_fob_get_state(fob_state_t *out);

#ifdef __cplusplus
}
#endif

#endif /* BLE_FOB_H */
