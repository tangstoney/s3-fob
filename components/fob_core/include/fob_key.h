/*
 * fob_key.h - 按键消抖与短按 / 长按识别
 *
 * 不依赖 GPIO 库：调用方周期性传入 pressed_mask 即可。
 */
#ifndef FOB_KEY_H
#define FOB_KEY_H

#include <stdbool.h>
#include <stdint.h>

#include "fob_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t debounce_ms;
    uint16_t long_ms;      /* 0 = 不识别长按 */
    uint16_t very_long_ms; /* 0 = 不识别超长按 */
} fob_key_cfg_t;

typedef enum {
    FOB_KEY_EV_SHORT = 0,
    FOB_KEY_EV_LONG,
    FOB_KEY_EV_VERY_LONG
} fob_key_event_t;

typedef void (*fob_key_event_cb)(fob_key_id_t key, fob_key_event_t ev,
                                 void *ctx);

typedef struct {
    fob_key_cfg_t cfg[FOB_KEY_COUNT];
    fob_key_event_cb cb;
    void *ctx;
    struct {
        uint8_t raw;
        uint8_t stable;
        uint8_t long_fired;
        uint8_t very_long_fired;
        uint32_t raw_since;
        uint32_t press_at;
    } st[FOB_KEY_COUNT];
} fob_key_scan_t;

void fob_key_init(fob_key_scan_t *scan, const fob_key_cfg_t cfg[FOB_KEY_COUNT],
                  fob_key_event_cb cb, void *ctx);

/* 周期调用（建议 10ms）。pressed_mask 的 bit i 对应按键 i，1 = 按下 */
void fob_key_update(fob_key_scan_t *scan, uint32_t now_ms,
                    uint32_t pressed_mask);

#ifdef __cplusplus
}
#endif

#endif /* FOB_KEY_H */
