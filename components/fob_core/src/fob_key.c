#include "fob_key.h"

#include <stddef.h>
#include <string.h>

static int32_t elapsed(uint32_t now, uint32_t since)
{
    return (int32_t)(now - since);
}

void fob_key_init(fob_key_scan_t *scan, const fob_key_cfg_t cfg[FOB_KEY_COUNT],
                  fob_key_event_cb cb, void *ctx)
{
    if (scan == NULL) {
        return;
    }
    memset(scan, 0, sizeof(*scan));
    if (cfg != NULL) {
        memcpy(scan->cfg, cfg, sizeof(scan->cfg));
    }
    scan->cb = cb;
    scan->ctx = ctx;
}

void fob_key_update(fob_key_scan_t *scan, uint32_t now_ms,
                    uint32_t pressed_mask)
{
    uint8_t i;

    if ((scan == NULL) || (scan->cb == NULL)) {
        return;
    }

    for (i = 0u; i < (uint8_t)FOB_KEY_COUNT; i++) {
        const fob_key_cfg_t *cf = &scan->cfg[i];
        uint8_t raw = (uint8_t)((pressed_mask >> i) & 0x01u);

        if (raw != scan->st[i].raw) {
            scan->st[i].raw = raw;
            scan->st[i].raw_since = now_ms;
        }

        /* 电平稳定超过消抖时间才认账 */
        if ((raw != scan->st[i].stable) &&
            (elapsed(now_ms, scan->st[i].raw_since) >=
             (int32_t)cf->debounce_ms)) {
            scan->st[i].stable = raw;
            if (raw != 0u) {
                scan->st[i].press_at = now_ms;
                scan->st[i].long_fired = 0u;
                scan->st[i].very_long_fired = 0u;
            } else if ((scan->st[i].long_fired == 0u) &&
                       (scan->st[i].very_long_fired == 0u)) {
                scan->cb((fob_key_id_t)i, FOB_KEY_EV_SHORT, scan->ctx);
            } else {
                /* 长按已经触发过，松手不再补短按 */
            }
        }

        if (scan->st[i].stable != 0u) {
            int32_t held = elapsed(now_ms, scan->st[i].press_at);

            if ((cf->long_ms > 0u) && (scan->st[i].long_fired == 0u) &&
                (held >= (int32_t)cf->long_ms)) {
                scan->st[i].long_fired = 1u;
                scan->cb((fob_key_id_t)i, FOB_KEY_EV_LONG, scan->ctx);
            }
            if ((cf->very_long_ms > 0u) &&
                (scan->st[i].very_long_fired == 0u) &&
                (held >= (int32_t)cf->very_long_ms)) {
                scan->st[i].very_long_fired = 1u;
                scan->cb((fob_key_id_t)i, FOB_KEY_EV_VERY_LONG, scan->ctx);
            }
        }
    }
}
