# ESP32-S3 SuperMini 硬件适配说明

> 板卡来源：<https://www.nologo.tech/product/esp32/esp32s3/esp32s3supermini/esp32S3SuperMini.html>
> 依据产品页、引脚图和原理图整理。实物请再对照丝印确认一次。

## 1. 板子关键参数

| 项目 | 参数 |
|---|---|
| 模组 | ESP32-S3FH4R2 / 原理图标注 ESP32-S3FN4R2，4MB Flash |
| 无线 | WiFi 802.11 b/g/n + BLE 5.0 |
| 板载 LED | GPIO48 同时接 WS2812 的 DI 和一颗红色 LED（经 1K 到 GND） |
| 板载按键 | RESET（CHIP_PU）、BOOT（GPIO0） |
| 对外排针 | GPIO1~GPIO13 + U0TXD(GPIO43)/U0RXD(GPIO44) |
| 供电 | USB Type-C 5V；背面 B+/B- 焊盘支持 3.3~6V 电池，TP4054 充电 |
| 原生 USB | GPIO19/20（未引出到排针） |
| ADC | ADC1：GPIO1~GPIO10；ADC2：GPIO11~GPIO20（部分被无线占用） |

## 2. 引脚分配

### 排针 H1（原理图 1~9）

| H1 脚位 | GPIO | 本工程用途 | 备注 |
|---|---|---|---|
| 1 | GPIO7 | 空闲 | |
| 2 | GPIO6 | **PAIR** 配对键 | 内部上拉，按键接 GND |
| 3 | GPIO5 | **CLEAR_ALARM** 撤销报警键 | 同上 |
| 4 | GPIO4 | **PANIC** 触发报警键 | 建议用带保护盖/防误触按键 |
| 5 | GPIO3 | **DISARM** 撤防键 | GPIO3 是 JTAG 相关 strapping 脚，正常按键无影响，但上电/下载时不要按住 |
| 6 | GPIO2 | **ARM** 布防键 | |
| 7 | GPIO1 | 电池检测（可选） | ADC1_CH0，默认未启用 |
| 8 | GPIO44 | U0RXD | 调试串口 |
| 9 | GPIO43 | U0TXD | 调试串口 |

### 排针 H2（原理图 1~9）

| H2 脚位 | 信号 | 本工程用途 |
|---|---|---|
| 9 | GPIO8 | 空闲 |
| 8 | GPIO9 | 空闲 |
| 7 | GPIO10 | 空闲 |
| 6 | GPIO11 | 空闲 |
| 5 | GPIO12 | 空闲 |
| 4 | GPIO13 | 空闲 |
| 3 | 3V3 | 电源 |
| 2 | GND | 地 |
| 1 | VBUS | USB 5V |

> 板子很小，H1/H2 的丝印方向与原理图可能镜像；接线前用万用表确认 GND/3V3。

## 3. 五个按键接法

全部使用**内部上拉 + 按键接 GND**，不需要外部电阻：

```
GPIOx ──────┬──── 按键 ──── GND
            │
       芯片内部上拉
```

`board_port.c` 每 10ms 读一次电平，按下为低。若按键线较长（>20cm），建议在 GPIO 与 GND 之间加 100nF 去抖电容。

板上自带的 BOOT 键接 GPIO0，当前不参与业务；调试时可以临时把它当作某个按键使用。

## 4. 板载 LED

原理图上 GPIO48 同时接了：

- WS2812 的 DI（SMD 0807，VDD=3V3）
- 一颗红色 LED：GP48 → R1 1K → LED → GND

红色 LED 需要 GPIO **持续高电平**才亮，而 WS2812 一帧只有约 30us，
用 WS2812 时序去驱动普通红灯基本看不到光。

`board_led.c` 提供两种后端，由 `board_supermini.h` 选择：

| 宏 | 行为 |
|---|---|
| `BOARD_LED_USE_WS2812 = 0`（默认） | GPIO 直驱，红灯亮/灭。适合实际只贴了红灯的板子 |
| `BOARD_LED_USE_WS2812 = 1` | RMT 发送 WS2812 时序，支持 RGB。适合 WS2812 实际贴片的板子 |

上电时 `board_led_init()` 会让红灯闪 150ms，作为 LED 通路自检。
语义映射见 `board_led.c` 的 `map_indication()`；GPIO 模式下颜色被忽略，
只保留亮/灭和闪烁次数。

## 5. 电池与电量检测

### 现状

板子背面有 B+/B- 焊盘，电池经 TP4054 充电，但**没有电池电压检测电路**。
因此默认 `BOARD_HAS_BATTERY_SENSE = 0`，`battery_pct()` 固定返回 100。

### 自行加分压（可选）

```
BAT+ ── R_TOP ──┬── GPIO1 (ADC1_CH0)
                │
             R_BOTTOM
                │
GND ────────────┴── GND
```

- 默认参数：`R_TOP = R_BOTTOM = 100k`，4.2V 时 GPIO1 约 2.1V
- 100nF 并联在 R_BOTTOM 上，改善 ADC 采样
- 改 `board_supermini.h`：`BOARD_HAS_BATTERY_SENSE 1`
- 低功耗提醒：100k+100k 在 4.2V 下约 21µA，对 43µA 的深睡电流来说很显著。
  可用 1M/1M（约 2.1µA）+ 100nF，但需要实测 ADC 精度。
- 当前换算为粗略线性（3.3V=0%，4.2V=100%），正式版应使用 `adc_cali` 校准曲线，
  并按电池放电曲线做分段映射。

### 充电与 USB 共存

USB 插入时 VBUS 经 TP4054 给电池充电，同时给板子供电。软件无需处理，
但电量显示在充电时会偏差，必要时可加充电状态脚判断（当前硬件未引出）。

## 6. 调试

- 默认控制台：USB Serial/JTAG（`CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG=y`），
  直接用板载 USB-C 接电脑即可，命令提示符是 `fob> `
- 烧录/监视：`idf.py -p COMx flash monitor`
- 下载模式：按住 BOOT 再按 RESET
- 备用串口：GPIO43(TX)/GPIO44(RX)，115200；如果改回 UART 控制台，把
  `CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG` 关掉、`CONFIG_ESP_CONSOLE_UART_DEFAULT` 打开
- 无实体按键时用命令模拟：

```text
fob> key arm
fob> key panic
fob> bat 98
fob> status
```

## 7. 与 N32 移植的关系

本板只承担“业务模拟 + 联调”。移植到 N32 时：

- `components/fob_core` 一行不改
- 重写 `fob_app` 的按键 / LED / 电量 / 存储 / BLE 适配
- `fob_port_t` 接口保持不变

## 8. 待硬件确认

- WS2812 实物颜色顺序（GRB / RGB）与数量
- 按键手感与是否加防误触结构
- 电池容量与分压电阻取值
- 是否需要充电状态检测
- 深睡唤醒方案（5 个按键分别用 GPIO 唤醒还是二极管汇总到一条唤醒线）
