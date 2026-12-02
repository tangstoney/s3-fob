/*
 * fob_types.h - 遥控器业务公共类型
 *
 * 纯 C，无任何平台依赖，ESP32-S3 模拟与 N32 移植共用。
 */
#ifndef FOB_TYPES_H
#define FOB_TYPES_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FOB_CORE_VERSION 0x0001u

/* ---------------- 按键 ---------------- */

typedef enum {
    FOB_KEY_ARM = 0,         /* 布防 */
    FOB_KEY_DISARM,          /* 撤防（报警中 = 撤销报警 + 撤防） */
    FOB_KEY_PANIC,           /* 触发报警，长按 */
    FOB_KEY_CLEAR_ALARM,     /* 撤销报警 */
    FOB_KEY_PAIR,            /* 配对 / 解绑 */
    FOB_KEY_COUNT
} fob_key_id_t;

/* ---------------- 命令与回执 ---------------- */

typedef enum {
    FOB_CMD_NONE = 0x00,
    FOB_CMD_ARM = 0x01,
    FOB_CMD_DISARM = 0x02,
    FOB_CMD_PANIC = 0x03,
    FOB_CMD_CLEAR_ALARM = 0x04
} fob_cmd_t;

typedef enum {
    FOB_ACK_OK = 0x00,
    FOB_ACK_REJECTED_STATE = 0x01, /* 主机当前状态不允许 */
    FOB_ACK_REJECTED_AUTH = 0x02,  /* 鉴权 / 绑定失败 */
    FOB_ACK_UNKNOWN_CMD = 0x03
} fob_ack_result_t;

/* ---------------- 状态 ---------------- */

/* 主机侧安防状态，遥控器本地保存镜像 */
typedef enum {
    FOB_PROTECTION_UNKNOWN = 0,
    FOB_PROTECTION_DISARMED,
    FOB_PROTECTION_ARMED,
    FOB_PROTECTION_ALARM
} fob_protection_t;

typedef enum {
    FOB_LINK_DOWN = 0,
    FOB_LINK_CONNECTING,
    FOB_LINK_UP
} fob_link_state_t;

typedef enum {
    FOB_BINDING_NONE = 0,
    FOB_BINDING_BOUND
} fob_binding_t;

/* 对上层（UI / 测试）只读暴露的遥控器状态 */
typedef struct {
    fob_binding_t binding;
    fob_link_state_t link;
    fob_protection_t protection;
    bool pairing_window;
    bool busy; /* 正在执行命令 */
    uint8_t battery_pct;
} fob_ui_state_t;

/* ---------------- 用户反馈语义 ----------------
 *
 * 业务层只给出语义，LED 颜色 / 闪烁方式由 port 层决定。
 */
typedef enum {
    FOB_IND_NONE = 0,
    FOB_IND_ARM_OK,
    FOB_IND_DISARM_OK,
    FOB_IND_PANIC_SENT,
    FOB_IND_CLEAR_OK,
    FOB_IND_ERR_UNBOUND,        /* 未绑定 */
    FOB_IND_ERR_NO_LINK,        /* 连不上主机 */
    FOB_IND_ERR_NO_ACK,         /* 主机无回执 */
    FOB_IND_ERR_REJECTED,       /* 主机拒绝 */
    FOB_IND_ERR_INVALID_STATE,  /* 本地判断状态不允许 */
    FOB_IND_PAIRING,            /* 进入配对广播 */
    FOB_IND_PAIR_OK,            /* 绑定成功 */
    FOB_IND_UNBOUND_OK,         /* 解绑成功 */
    FOB_IND_LOW_BATTERY,        /* 低电提示 */
    FOB_IND_STATE_ARMED,        /* 主机状态变化提示 */
    FOB_IND_STATE_DISARMED,
    FOB_IND_STATE_ALARM
} fob_indication_t;

#ifdef __cplusplus
}
#endif

#endif /* FOB_TYPES_H */
