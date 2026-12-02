/*
 * app_console.h - USB Serial/JTAG 命令控制台
 *
 * 由于板子上只有一个 RGB LED，按键和电量通过串口命令模拟：
 *   fob> key arm
 *   fob> key disarm
 *   fob> key panic
 *   fob> key clear
 *   fob> key pair
 *   fob> key unbind
 *   fob> bat 98
 *   fob> status
 *   fob> help
 */
#ifndef APP_CONSOLE_H
#define APP_CONSOLE_H

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t app_console_init(void);

#ifdef __cplusplus
}
#endif

#endif /* APP_CONSOLE_H */
