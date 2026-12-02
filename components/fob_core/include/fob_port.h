/*
 * fob_port.h - 业务核心与平台之间的接口
 *
 * 平台侧（ESP32-S3 / N32）实现这些函数，业务核心只依赖本接口。
 */
#ifndef FOB_PORT_H
#define FOB_PORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fob_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 存储 key（NVS / Flash） */
#define FOB_STORE_KEY 0x464F4231u /* "FOB1" */

typedef struct fob_port_s {
    /* 毫秒时钟，允许 32 位回绕 */
    uint32_t (*now_ms)(void);

    /* 低电平/高电平由平台决定，bit i = 按键 i 是否按下 */
    uint32_t (*key_mask)(void);

    /* 开始广播并等待主机连接。
     * pairing = true 时开放配对窗口（允许新主机绑定）。
     * 返回 false 表示射频未就绪。 */
    bool (*link_start)(bool pairing);

    /* 停止广播 / 主动断开 */
    void (*link_stop)(void);

    /* 删除 BLE 协议栈中的绑定密钥（可为 NULL） */
    void (*bond_clear)(void);

    /* 发送一帧完整数据（不经业务层再组帧），返回是否已交给链路层 */
    bool (*tx)(const uint8_t *data, uint16_t len);

    /* 输出反馈语义。aux 为附带参数（如电量百分比） */
    void (*indicate)(fob_indication_t ind, uint8_t aux);

    /* 掉电存储，返回 true 表示成功。可为 NULL（则不做持久化） */
    bool (*store_read)(uint32_t key, void *buf, size_t len);
    bool (*store_write)(uint32_t key, const void *buf, size_t len);

    /* 电量 0-100；没有硬件检测时返回 100。可为 NULL */
    uint8_t (*battery_pct)(void);

    /* 空闲时进入低功耗（可选，可为 NULL） */
    void (*idle)(void);
} fob_port_t;

#ifdef __cplusplus
}
#endif

#endif /* FOB_PORT_H */
