/*
 * board_supermini.h - ESP32-S3 SuperMini（nologo）板级定义
 *
 * 参考：
 *   https://www.nologo.tech/product/esp32/esp32s3/esp32s3supermini/esp32S3SuperMini.html
 *   - 芯片页面标注 ESP32-S3FH4R2 / 原理图标注 ESP32-S3FN4R2，4MB Flash
 *   - 板载 WS2812 RGB LED 接 GPIO48
 *   - BOOT 键 GPIO0，RESET 接 CHIP_PU
 *   - 背面 B+/B- 电池焊盘（3.3~6V 输入，USB 充电，TP4054）
 *   - 外排针：GPIO1~GPIO13 + U0TXD(GPIO43)/U0RXD(GPIO44)
 *   - 原生 USB 为 GPIO19/20，未引出到排针
 *
 * 注意：本板**没有**电池电压检测电路，BAT 只进充电芯片。
 * 要测电量需要外部分压到 GPIO1（ADC1_CH0），默认关闭。
 */
#ifndef BOARD_SUPERMINI_H
#define BOARD_SUPERMINI_H

#include <stdbool.h>
#include <stdint.h>

/* ---------------- 按键 ----------------
 *
 * 5 个按键全部接 GND，使用芯片内部上拉，按下为低电平。
 * 对应 H1 排针（从上到下：GP7, GP6, GP5, GP4, GP3, GP2, GP1, RXD, TXD）。
 *
 *   FOB_KEY_ARM         -> GPIO2  (H1 pin 6)
 *   FOB_KEY_DISARM      -> GPIO3  (H1 pin 5)
 *   FOB_KEY_PANIC       -> GPIO4  (H1 pin 4)
 *   FOB_KEY_CLEAR_ALARM -> GPIO5  (H1 pin 3)
 *   FOB_KEY_PAIR        -> GPIO6  (H1 pin 2)
 *
 * 预留：GPIO7 (H1 pin 1)、GPIO8~13 (H2) 未使用。
 * 板上 BOOT 键是 GPIO0，可用于调试，不占用业务按键。
 */
#define BOARD_KEY_ARM_GPIO 2
#define BOARD_KEY_DISARM_GPIO 3
#define BOARD_KEY_PANIC_GPIO 4
#define BOARD_KEY_CLEAR_ALARM_GPIO 5
#define BOARD_KEY_PAIR_GPIO 6

#define BOARD_KEY_ACTIVE_LEVEL 0 /* 低电平按下 */

/* ---------------- 电池检测 ----------------
 *
 * 默认关闭（板上无检测电路）。
 * 若外接 100k/100k 分压到 GPIO1：BAT+ --- R_TOP --- GPIO1 --- R_BOTTOM --- GND，
 * 并把 BOARD_HAS_BATTERY_SENSE 改为 1。
 *
 * 注意功耗：100k+100k 在 4.2V 时约 21uA，对纽扣/小锂电偏大；
 * 更省电可用 1M/1M（约 2.1uA），但 ADC 输入阻抗需要并联 100nF。
 */
#define BOARD_HAS_BATTERY_SENSE 0
#define BOARD_BATTERY_ADC_GPIO 1     /* ADC1_CH0 */
#define BOARD_BATTERY_ADC_CHANNEL 0  /* ADC_CHANNEL_0 */
#define BOARD_BATTERY_R_TOP 100000   /* 欧姆 */
#define BOARD_BATTERY_R_BOTTOM 100000 /* 欧姆 */

/* ---------------- LED ----------------
 *
 * 原理图：GPIO48 同时接 WS2812 的 DI 和一颗红色 LED（GP48 -> R1 1K -> LED -> GND）。
 *
 * 红色 LED 需要 GPIO 持续高电平才亮；WS2812 数据帧只有 24 bit（约 30us），
 * 用 WS2812 时序驱动红色 LED 基本看不到光。
 *
 * 默认按“红色 LED + GPIO 直驱”工作。如果实际板子上贴了 WS2812 并且需要
 * RGB 颜色反馈，把 BOARD_LED_USE_WS2812 改成 1。
 */
#define BOARD_LED_USE_WS2812 0
#define BOARD_LED_GPIO 48
#define BOARD_LED_ACTIVE_LEVEL 1 /* 红灯：高电平点亮 */
#define BOARD_LED_BRIGHTNESS 40  /* 仅 WS2812 模式使用，0~255 */

/* ---------------- 其它 ---------------- */
#define BOARD_BOOT_GPIO 0
#define BOARD_UART_TX_GPIO 43
#define BOARD_UART_RX_GPIO 44

#endif /* BOARD_SUPERMINI_H */
