/*
 * board_port.h - 板级初始化（Fob 模拟只需要 LED）
 */
#ifndef BOARD_PORT_H
#define BOARD_PORT_H

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t board_port_init(void);

#ifdef __cplusplus
}
#endif

#endif /* BOARD_PORT_H */
