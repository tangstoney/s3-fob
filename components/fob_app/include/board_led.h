/*
 * board_led.h - 板载 WS2812 语义反馈
 *
 * 业务层只给 fob_indication_t，这里决定颜色和闪烁方式。
 * 新指示会打断正在播放的旧指示（最新事件优先）。
 */
#ifndef BOARD_LED_H
#define BOARD_LED_H

#include <stdbool.h>
#include <stdint.h>

#include "fob_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 初始化 RMT 并启动 LED 任务。失败时所有指示变为空操作 */
bool board_led_init(void);

/* 线程安全，可从任意任务调用 */
void board_led_indicate(fob_indication_t ind, uint8_t aux);

#ifdef __cplusplus
}
#endif

#endif /* BOARD_LED_H */
