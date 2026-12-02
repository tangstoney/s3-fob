# s3-fob — rd91 蓝牙钥匙遥控器（Fob）模拟端

> 用 ESP32-S3 模拟 N32WB033 的 Fob 遥控器，按公司 APR 近场协议与 rd91 Hub 联调。
> 实物 KEY01（N32WB033 + CR2450）还没到，所以**按键、电量、LED 全部是命令行模拟**，
> 只保留真实 BLE 链路和真实串口控制台。

- 仓库：<https://github.com/tangstoney/s3-fob>
- 协议权威文档（Hub 仓库）：
  `D:\Tangshi\Programs\Hqvt\rd91\firmware\rd91_hub033\docs\fob-smoke-protocol.md`
  以及公司 `Link-rules` 的 `BLE协议规范.md`

## 1. 当前进度总览

百分比是**当前 demo 进度估算**，不是产线完成度。

| 模块 | 完成度 | 验证状态 |
|---|---:|---|
| APR 广播 / 名字 / FFF4 / FFF3 | 95% | Hub 已实际扫描并连上 |
| GATT `0xFFF0` / `FFF1` Notify / `FFF2` Write | 95% | Hub 已订阅并收到数据 |
| A6 分片 / A5 逻辑帧 / CRC8 | 100% | 由 cmd0/cmd3/cmd4 实测通过 |
| cmd0 身份握手（38 字节，含 customer_id） | 100% | 已验证 |
| cmd3 调试 secret | 100% | 已验证 |
| cmd4 读 DP（读全部/点名） | 100% | 读全部已验证（17 字节 TLV） |
| cmd6 周期上报（batt + link） | 100% | 已验证，手机侧能看到数据 |
| cmd5 写 `arm_cmd` | 95% | 串口模拟 + 主控日志已审核，通路正常；无物理键 |
| 5 个按键 `btn_event` | 95% | 串口模拟 + 主控日志已审核，动作正常；无物理键 |
| 电量 / link_state 模拟 | 95% | 周期上报已验证，手机侧可见 |
| LED 指示 | 40% | 目前只有虚拟日志，无 GPIO |
| 真实 N32 KEY01 硬件 | 0% | 板子未到，未移植 |
| **整体 demo** | **约 70%** | 链路已通，业务待完整验证 |

## 2. 业务功能（Fob）

### 2.1 五个按键

| 模拟命令 | 物理键 | 功能 | `btn_event` |
|---|---|---|---:|
| `fob btn 1` | KEY1 PB1 | 布防 | 1 |
| `fob btn 2` | KEY2 PB2 | 撤防 | 2 |
| `fob btn 3` | KEY3 PB3 | 报警：Hub 先放语音，再让 Smoke 放烟 | 3 |
| `fob btn 4` | KEY4 PB4 | 取消报警/静音（不撤防） | 4 |
| `fob btn 5` | KEY5 PB6 | 蓝牙配对：Hub 打开配对窗口 | 5 |

- 按键按下立即 `cmd6` 上报 `btn_event`，然后清 0；
- KEY3 是手动报警，bypass 授权模式；KEY4 只静音，不改变 `arm_state`；
- 真实硬件上 PB4/PB6 与 USART2 / LOG_USART1 复用，移植时注意。

### 2.2 Fob DP

| dpid | 名称 | 读写 | 值 |
|---:|---|---|---|
| `0x01` | `batt_level` | R | 0 满（≥2.9V）/ 1 良好（2.6~2.9V）/ 2 低（<2.6V） |
| `0x02` | `link_state` | R | 0 未连 Hub / 1 已连 Hub |
| `0x03` | `btn_event` | R | 1~5，上报后清 0 |
| `0x04` | `arm_state` | R | 0 撤防 / 1 布防（Hub 写 `arm_cmd` 后） |
| `0x05` | `fw_version` | R | u8[3] = 0.0.1 |
| `0x20` | `arm_cmd` | RW | Hub→Fob：0 撤防 / 1 布防 |

- 连接并通过 cmd3 后，每 **1s** 用 `cmd6/0x86` 上报 `batt_level + link_state`
  - 项目文档写 5s；本次 demo 按需求用 1s，宏 `FOB_REPORT_PERIOD_MS`
- `btn_event` 立即上报，然后清 0
- Hub 写 `arm_cmd` 后，Fob 更新 `arm_state` 并给 LED 反馈
- cmd4 读全部返回 `0x01..0x05`；点名读按请求，未知 dpid 跳过

## 3. 实测验证到哪一步

以下来自 Fob 串口与 Hub 实际连接日志：

```text
FOB_APP_ENTER
FOB_NVS_OK
FOB_BLE_SYNC
FOB_ADV_START
FOB_INIT_OK

FOB_CONNECT                 (connected, conn=1, mtu=23)
notify subscribe=1          (Hub 订阅 FFF1)
FOB_CMD0                    (cmd0 身份握手，Fob 回 3 个 notify)
FOB_CMD3_OK                 (调试 secret 校验通过)
cmd4 cnt=0 -> 17 bytes tlv  (Hub 读全部 DP，Fob 回 17 字节 TLV)
cmd6 1Hz                    (周期上报 batt/link，手机侧可见)
... 
notify subscribe=0
FOB_DISCONNECT              (reason=520 = HCI 0x08 连接超时)
FOB_ADV_START               (Fob 重新广播)
```

已验证：

- 真实 BLE 广播、Hub 扫描/连接
- FFF1 订阅、A6/A5 收发、CRC
- cmd0 身份（38 字节，含 `customer_id=DD0000`）
- cmd3 调试 secret
- cmd4 读全部 DP
- cmd6 周期上报
- Hub 断开后 Fob 自动重新广播

另外，已用串口模拟执行 `fob btn 1..5` / `fob set batt` / `fob link`，
主控侧日志审核确认：

- `btn_event 1~5` 通路正常，Hub 按预期执行布防/撤防/报警/静音/配对动作
- Hub 下发 `cmd5 arm_cmd`，Fob 更新 `arm_state`
- 手机侧能看到电量、按键等聚合数据

**尚未验证**：

- 真实物理按键（KEY01 PB1..PB6）——硬件未到，按键消抖/长按/复用脚还没测
- 真实 N32WB033 / CR2450 / PC11 / ADC
- 量产配对、白名单、安全流程

## 4. 哪些是真实的，哪些是模拟的

| 项 | 实际 / 模拟 | 说明 |
|---|---|---|
| ESP32-S3 板上的固件 | **实际** | 固件真实运行在 COM6 的 ESP32-S3 上 |
| NimBLE BLE 协议栈 / 广播 / GATT | **实际** | 真实射频，Hub 实际连接并收发包 |
| 串口控制台 | **实际** | UART 115200，`fob>` 提示符 |
| rd91 Hub（N32WB033）central | **实际** | Hub 侧已实际连接 Fob、订阅、cmd0/cmd3/cmd4 |
| 手机 ↔ Hub | **实际**（非本仓库） | 手机已连 Hub，手机侧看数据 |
| Smoke ↔ Hub | **实际**（非本仓库） | 已连接，Hub 负责放烟命令 |
| 5 个按键 | **模拟** | `fob btn 1..5` 注入；主控日志已验证通路，无物理 GPIO |
| 电量 | **模拟** | 用 `fob set batt 0/1/2` 注入，无真实 ADC |
| `link_state` | **模拟 DP** | `fob link 0/1` 只改上报值，不会真的断开 BLE |
| LED 指示 | **模拟** | 只打日志，没有 GPIO / PC11 红灯 |
| N32WB033 遥控器 / CR2450 / PB1..PB6 / PC11 | **未使用** | KEY01 实物未到，未移植、未验证 |

> 手机不直接连 Fob；手机只连 Hub。Fob 只做 peripheral，Hub 做 central。

## 5. 串口测试命令（全部可复制）

```text
help
fob state
fob set batt 0
fob set batt 1
fob set batt 2
fob btn 1
fob btn 2
fob btn 3
fob btn 4
fob btn 5
fob link 0
fob link 1
fob state
```

说明：

- `fob state`：查看 name / connected / subscribed / authed / batt / link / btn / arm / fw
- `fob set batt 0|1|2`：设置电量枚举；连接后会立即 `cmd6` 上报，Hub/手机更新 `fob_batt`
- `fob btn 1..5`：模拟按键；连接后立即上报 `btn_event`，Hub 执行对应动作
- `fob link 0|1`：设置上报的 `link_state`；不会断开 BLE
- 只有在 **connected + cmd3 通过 + FFF1 已订阅** 时才会发送；否则串口提示
  `btn N kept: link not ready`

建议测试顺序：

```text
fob state
fob set batt 2
fob btn 1
fob state
fob btn 2
fob state
fob btn 3
fob btn 4
fob btn 5
fob set batt 0
fob link 0
fob link 1
fob state
```

## 6. 构建与烧录

当前测试板串口：**COM6**。

```bash
idf.py build
idf.py -p COM6 flash monitor
```

## 7. 代码结构

```text
components/fob_app/
  include/ble_fob.h        APR 常量、状态、命令行接口
  src/ble_fob.c            广播 / GATT / A6A5 / cmd0/3/4/5/6 / DP
  src/app_console.c        fob 命令行
  src/fob_app.c            应用入口
  src/board_port.c         板级初始化（纯虚拟）
  src/board_led.c          LED 指示（纯日志，无 GPIO）
components/fob_core/       上一版自定义 Fob 业务的遗留代码
                           （当前只复用 CRC8 和指示枚举，状态机不再使用）
main/main.c                NVS + fob_app_init + 10ms 循环
host_test/                 旧 fob_core 的 PC 单测（遗留）
docs/                      旧自定义协议文档（遗留，APR 协议以 Hub 仓库为准）
```

## 8. 已知限制 / 待办

1. **真实物理按键未验证**：cmd5 / btn_event 已通过串口模拟和主控日志审核，
   但 KEY01 的 PB1..PB6 实物按键、消抖/长按/复用脚还没测
2. **LED 是虚拟的**：没有 GPIO；真实 KEY01 的 PC11 红灯和按键/ADC 未移植
3. **link_state 只是 DP**：`fob link 0` 不会真的断开 BLE
4. **上报周期**：代码 1s，项目文档 5s；如需一致改 `FOB_REPORT_PERIOD_MS`
5. **N32WB033 移植未开始**：目标硬件未到
6. **旧代码/文档**：`fob_core`、`docs/business-spec.md`、`docs/ble-host-integration.md`
   是上一版自定义协议，已被 APR 取代，仅作历史参考

## 9. 下一步

- 真实 KEY01 按键 / ADC / LED 到货后移植并联调
- 物理按键消抖、长按、PB4/PB6 与 USART2/LOG_USART1 复用脚验证
- N32WB033 平台移植（重写 `fob_app` 的 BLE/按键/ADC/LED 适配层）
- 量产配对、白名单、安全流程（demo 之后）
