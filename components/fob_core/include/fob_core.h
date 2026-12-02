/*
 * fob_core.h - 遥控器业务状态机与命令执行引擎
 *
 * 用法：
 *   fob_core_cfg_t cfg;
 *   fob_core_default_cfg(&cfg);
 *   cfg.port = &my_port;
 *   fob_core_init(&core, &cfg);
 *   while (1) { fob_core_tick(&core); delay_ms(10); }
 *
 * 平台事件通过 fob_core_on_link / fob_core_on_rx 注入，
 * 所有硬件动作通过 fob_port_t 回调完成。
 */
#ifndef FOB_CORE_H
#define FOB_CORE_H

#include <stdbool.h>
#include <stdint.h>

#include "fob_key.h"
#include "fob_port.h"
#include "fob_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const fob_port_t *port;

    /* 按键时序；0 表示不识别长按 */
    uint16_t key_long_ms[FOB_KEY_COUNT];
    uint16_t key_very_long_ms[FOB_KEY_COUNT];
    uint16_t debounce_ms;

    uint32_t connect_timeout_ms; /* 广播后等待主机连接 */
    uint32_t ack_timeout_ms;     /* 等待 ACK */
    uint8_t ack_retries;         /* 重发次数（总发送 = 1 + retries） */
    uint32_t repeat_guard_ms;    /* 同命令重复触发保护 */
    uint32_t pairing_window_ms;  /* 配对广播窗口 */
    uint32_t pair_hold_ms;       /* 配对成功后保持连接的时间，便于主机订阅 */
    uint32_t link_hold_ms;       /* 命令成功后保持链路的时间 */
    uint32_t idle_sleep_ms;      /* 空闲多久请求休眠，0 = 不请求 */
    uint8_t low_battery_pct;     /* 低电提示阈值 */
} fob_core_cfg_t;

typedef enum {
    FOB_PHASE_IDLE = 0,
    FOB_PHASE_LINKING,   /* 等待主机连接 */
    FOB_PHASE_WAIT_ACK,  /* 已发送，等待回执 */
    FOB_PHASE_LINK_HOLD  /* 命令成功，保持链路收状态帧 */
} fob_phase_t;

/* 内部状态，头文件暴露是为了支持静态分配；上层不要直接改字段 */
typedef struct fob_core {
    fob_core_cfg_t cfg;
    fob_key_scan_t keys;
    fob_ui_state_t ui;

    fob_cmd_t cmd;
    uint16_t cmd_seq;
    uint16_t seq; /* 滚动序号，持久化 */
    uint8_t retries_left;
    fob_phase_t phase;
    bool we_started_link;
    bool pairing;
    bool bound;
    bool idle_notified;
    uint8_t battery;
    fob_protection_t pre_alarm;

    uint32_t deadline;
    uint32_t pairing_deadline;
    uint32_t last_activity;
    uint32_t last_cmd_at[FOB_CMD_CLEAR_ALARM + 1];
} fob_core_t;

/* 填充业务默认参数（必须先调用，再按需覆盖） */
void fob_core_default_cfg(fob_core_cfg_t *cfg);

/* 初始化。会从 port 读取持久化状态 */
bool fob_core_init(fob_core_t *core, const fob_core_cfg_t *cfg);

/* 周期调用，建议 10ms */
void fob_core_tick(fob_core_t *core);

/* 链路事件（由 BLE 栈回调） */
void fob_core_on_link(fob_core_t *core, fob_link_state_t state);

/* 主机完成绑定 */
void fob_core_on_bound(fob_core_t *core);

/* 收到主机数据 */
void fob_core_on_rx(fob_core_t *core, const uint8_t *data, uint16_t len);

/* 只读状态，用于 LED / 测试 / 调试 */
const fob_ui_state_t *fob_core_state(const fob_core_t *core);

#ifdef __cplusplus
}
#endif

#endif /* FOB_CORE_H */
