#include "fob_core.h"

#include <stddef.h>
#include <string.h>

#include "fob_proto.h"

#define FOB_PERSIST_MAGIC 0x464F4231u
#define FOB_PERSIST_VERSION 0x0001u

/* 掉电保存内容；BLE 绑定密钥由协议栈自己保存 */
typedef struct {
    uint32_t magic;
    uint16_t version;
    uint8_t bound;
    uint8_t protection;
    uint16_t seq;
    uint16_t reserved;
} fob_persist_t;

static bool time_reached(uint32_t now, uint32_t t)
{
    return (int32_t)(now - t) >= 0;
}

static bool command_active(const fob_core_t *c)
{
    return (c->phase == FOB_PHASE_LINKING) ||
           (c->phase == FOB_PHASE_WAIT_ACK);
}

static void ind(fob_core_t *c, fob_indication_t i, uint8_t aux)
{
    if ((c->cfg.port != NULL) && (c->cfg.port->indicate != NULL)) {
        c->cfg.port->indicate(i, aux);
    }
}

static void persist(const fob_core_t *c)
{
    fob_persist_t p;

    if ((c->cfg.port == NULL) || (c->cfg.port->store_write == NULL)) {
        return;
    }
    memset(&p, 0, sizeof(p));
    p.magic = FOB_PERSIST_MAGIC;
    p.version = FOB_PERSIST_VERSION;
    p.bound = c->bound ? 1u : 0u;
    p.protection = (uint8_t)c->ui.protection;
    p.seq = c->seq;
    (void)c->cfg.port->store_write(FOB_STORE_KEY, &p, sizeof(p));
}

static void check_battery(fob_core_t *c)
{
    uint8_t b = 100u;

    if (c->cfg.port->battery_pct != NULL) {
        b = c->cfg.port->battery_pct();
    }
    c->battery = b;
    c->ui.battery_pct = b;
    if (b < c->cfg.low_battery_pct) {
        ind(c, FOB_IND_LOW_BATTERY, b);
    }
}

static void set_protection(fob_core_t *c, fob_protection_t p)
{
    if (c->ui.protection == p) {
        return;
    }
    if ((p == FOB_PROTECTION_ALARM) &&
        (c->ui.protection != FOB_PROTECTION_ALARM)) {
        c->pre_alarm = c->ui.protection;
    }
    c->ui.protection = p;
    persist(c);
}

static bool state_allows(const fob_core_t *c, fob_cmd_t cmd)
{
    switch (cmd) {
    case FOB_CMD_ARM:
        return (c->ui.protection == FOB_PROTECTION_DISARMED) ||
               (c->ui.protection == FOB_PROTECTION_UNKNOWN);
    case FOB_CMD_DISARM:
        /* 报警中撤防 = 撤销报警 + 撤防；撤防状态本身不允许再撤防 */
        return c->ui.protection != FOB_PROTECTION_DISARMED;
    case FOB_CMD_PANIC:
        return true;
    case FOB_CMD_CLEAR_ALARM:
        return (c->ui.protection == FOB_PROTECTION_ALARM) ||
               (c->ui.protection == FOB_PROTECTION_UNKNOWN);
    default:
        return false;
    }
}

static void indicate_cmd_ok(fob_core_t *c)
{
    switch (c->cmd) {
    case FOB_CMD_ARM:
        ind(c, FOB_IND_ARM_OK, 0u);
        break;
    case FOB_CMD_DISARM:
        ind(c, FOB_IND_DISARM_OK, 0u);
        break;
    case FOB_CMD_PANIC:
        ind(c, FOB_IND_PANIC_SENT, 0u);
        break;
    case FOB_CMD_CLEAR_ALARM:
        ind(c, FOB_IND_CLEAR_OK, 0u);
        break;
    default:
        break;
    }
}

static void apply_ack(fob_core_t *c)
{
    switch (c->cmd) {
    case FOB_CMD_ARM:
        set_protection(c, FOB_PROTECTION_ARMED);
        break;
    case FOB_CMD_DISARM:
        set_protection(c, FOB_PROTECTION_DISARMED);
        break;
    case FOB_CMD_CLEAR_ALARM:
        if (c->pre_alarm == FOB_PROTECTION_ARMED) {
            set_protection(c, FOB_PROTECTION_ARMED);
        } else if (c->pre_alarm == FOB_PROTECTION_DISARMED) {
            set_protection(c, FOB_PROTECTION_DISARMED);
        } else {
            set_protection(c, FOB_PROTECTION_UNKNOWN);
        }
        break;
    case FOB_CMD_PANIC:
        set_protection(c, FOB_PROTECTION_ALARM);
        break;
    default:
        break;
    }
}

static void finish_command(fob_core_t *c, uint32_t now, bool success)
{
    c->cmd = FOB_CMD_NONE;
    c->ui.busy = false;
    c->last_activity = now;
    c->idle_notified = false;

    if (success && (c->cfg.link_hold_ms > 0u) &&
        (c->ui.link == FOB_LINK_UP)) {
        c->phase = FOB_PHASE_LINK_HOLD;
        c->deadline = now + c->cfg.link_hold_ms;
        return;
    }

    c->phase = FOB_PHASE_IDLE;
    if (c->we_started_link && (c->ui.link != FOB_LINK_DOWN)) {
        c->cfg.port->link_stop();
        c->we_started_link = false;
        c->ui.link = FOB_LINK_DOWN;
    }
}

static void command_fail(fob_core_t *c, uint32_t now, fob_indication_t result)
{
    ind(c, result, 0u);
    finish_command(c, now, false);
}

static void send_command(fob_core_t *c, uint32_t now);

static void retry_or_fail(fob_core_t *c, uint32_t now)
{
    if (c->retries_left > 0u) {
        c->retries_left--;
        if (c->ui.link == FOB_LINK_UP) {
            send_command(c, now);
            return;
        }
        c->ui.link = FOB_LINK_CONNECTING;
        c->we_started_link = true;
        if (c->cfg.port->link_start(false)) {
            c->phase = FOB_PHASE_LINKING;
            c->deadline = now + c->cfg.connect_timeout_ms;
            return;
        }
        /* 射频仍未就绪，继续消耗重试次数（递归深度受 retries 限制） */
        retry_or_fail(c, now);
        return;
    }

    command_fail(c, now, (c->ui.link == FOB_LINK_UP) ? FOB_IND_ERR_NO_ACK
                                                     : FOB_IND_ERR_NO_LINK);
}

static void send_command(fob_core_t *c, uint32_t now)
{
    uint8_t frame[FOB_FRAME_CMD_LEN];
    uint16_t len;

    if (c->cmd == FOB_CMD_NONE) {
        return;
    }

    len = fob_proto_build_cmd((uint8_t)c->cmd, c->cmd_seq, frame);
    if (!c->cfg.port->tx(frame, len)) {
        retry_or_fail(c, now);
        return;
    }
    c->phase = FOB_PHASE_WAIT_ACK;
    c->deadline = now + c->cfg.ack_timeout_ms;
}

static void start_command(fob_core_t *c, fob_cmd_t cmd, uint32_t now)
{
    bool preempt = false;

    check_battery(c);

    if (!c->bound) {
        ind(c, FOB_IND_ERR_UNBOUND, 0u);
        return;
    }
    if (!state_allows(c, cmd)) {
        ind(c, FOB_IND_ERR_INVALID_STATE, 0u);
        return;
    }
    if (command_active(c)) {
        /* PANIC 可以抢占普通命令，其余命令在忙时忽略 */
        if (cmd != FOB_CMD_PANIC) {
            return;
        }
        preempt = true;
    }

    /* 同命令 2s 内重复触发保护 */
    if ((uint32_t)(now - c->last_cmd_at[cmd]) < c->cfg.repeat_guard_ms) {
        return;
    }

    c->last_cmd_at[cmd] = now;
    c->cmd = cmd;
    c->cmd_seq = ++c->seq;
    persist(c);

    c->retries_left = c->cfg.ack_retries;
    c->ui.busy = true;
    c->last_activity = now;
    c->idle_notified = false;

    if (preempt && (c->phase == FOB_PHASE_LINKING)) {
        /* 已经在连接，链路建立后直接发新命令 */
        c->deadline = now + c->cfg.connect_timeout_ms;
        return;
    }
    /* 结束保持阶段 / 被 PANIC 抢占的旧命令，统一回到空闲 */
    c->phase = FOB_PHASE_IDLE;

    if (c->ui.link == FOB_LINK_UP) {
        send_command(c, now);
        return;
    }

    c->ui.link = FOB_LINK_CONNECTING;
    c->we_started_link = true;
    if (!c->cfg.port->link_start(false)) {
        command_fail(c, now, FOB_IND_ERR_NO_LINK);
        return;
    }
    c->phase = FOB_PHASE_LINKING;
    c->deadline = now + c->cfg.connect_timeout_ms;
}

static void enter_pairing(fob_core_t *c, uint32_t now)
{
    if (c->bound || c->pairing || command_active(c)) {
        return;
    }

    /* 清掉可能残留的命令/保链状态：
     * 否则旧的 LINK_HOLD deadline 可能在配对连接期间到期并调用 link_stop */
    c->phase = FOB_PHASE_IDLE;
    c->cmd = FOB_CMD_NONE;
    c->ui.busy = false;
    c->deadline = now;

    c->pairing = true;
    c->ui.pairing_window = true;
    c->we_started_link = true;
    c->ui.link = FOB_LINK_CONNECTING;

    if (!c->cfg.port->link_start(true)) {
        c->pairing = false;
        c->ui.pairing_window = false;
        c->we_started_link = false;
        c->ui.link = FOB_LINK_DOWN;
        ind(c, FOB_IND_ERR_NO_LINK, 0u);
        return;
    }

    c->pairing_deadline = now + c->cfg.pairing_window_ms;
    ind(c, FOB_IND_PAIRING, 0u);
    c->last_activity = now;
    c->idle_notified = false;
}

static void unbind(fob_core_t *c, uint32_t now)
{
    check_battery(c);

    c->bound = false;
    c->ui.binding = FOB_BINDING_NONE;
    c->ui.protection = FOB_PROTECTION_UNKNOWN;
    c->pre_alarm = FOB_PROTECTION_UNKNOWN;
    c->pairing = false;
    c->ui.pairing_window = false;
    c->phase = FOB_PHASE_IDLE;
    c->ui.busy = false;
    c->cmd = FOB_CMD_NONE;

    if (c->cfg.port->bond_clear != NULL) {
        c->cfg.port->bond_clear();
    }
    if (c->we_started_link && (c->ui.link != FOB_LINK_DOWN)) {
        c->cfg.port->link_stop();
        c->we_started_link = false;
        c->ui.link = FOB_LINK_DOWN;
    }

    persist(c);
    ind(c, FOB_IND_UNBOUND_OK, 0u);

    /* 解绑后立刻开配对窗口，方便换主机 */
    enter_pairing(c, now);
}

static void handle_key(fob_core_t *c, fob_key_id_t key, fob_key_event_t ev,
                       uint32_t now)
{
    c->last_activity = now;
    c->idle_notified = false;

    switch (ev) {
    case FOB_KEY_EV_SHORT:
        switch (key) {
        case FOB_KEY_ARM:
            start_command(c, FOB_CMD_ARM, now);
            break;
        case FOB_KEY_DISARM:
            start_command(c, FOB_CMD_DISARM, now);
            break;
        case FOB_KEY_CLEAR_ALARM:
            start_command(c, FOB_CMD_CLEAR_ALARM, now);
            break;
        default:
            /* PANIC 只认长按；PAIR 只认长按 */
            break;
        }
        break;
    case FOB_KEY_EV_LONG:
        if (key == FOB_KEY_PANIC) {
            start_command(c, FOB_CMD_PANIC, now);
        } else if (key == FOB_KEY_PAIR) {
            enter_pairing(c, now);
        } else {
            /* 其他键没有长按业务 */
        }
        break;
    case FOB_KEY_EV_VERY_LONG:
        if (key == FOB_KEY_PAIR) {
            unbind(c, now);
        }
        break;
    default:
        break;
    }
}

static void key_cb(fob_key_id_t key, fob_key_event_t ev, void *ctx)
{
    fob_core_t *c = (fob_core_t *)ctx;
    uint32_t now;

    if ((c == NULL) || (c->cfg.port == NULL)) {
        return;
    }
    now = c->cfg.port->now_ms();
    handle_key(c, key, ev, now);
}

void fob_core_default_cfg(fob_core_cfg_t *cfg)
{
    uint8_t i;

    if (cfg == NULL) {
        return;
    }
    memset(cfg, 0, sizeof(*cfg));
    cfg->port = NULL;

    for (i = 0u; i < (uint8_t)FOB_KEY_COUNT; i++) {
        cfg->key_long_ms[i] = 0u;
        cfg->key_very_long_ms[i] = 0u;
    }
    cfg->key_long_ms[FOB_KEY_PANIC] = 2000u;
    cfg->key_long_ms[FOB_KEY_PAIR] = 3000u;
    cfg->key_very_long_ms[FOB_KEY_PAIR] = 10000u;

    cfg->debounce_ms = 20u;
    cfg->connect_timeout_ms = 2000u;
    cfg->ack_timeout_ms = 500u;
    cfg->ack_retries = 2u;
    cfg->repeat_guard_ms = 2000u;
    cfg->pairing_window_ms = 60000u;
    cfg->pair_hold_ms = 30000u;
    cfg->link_hold_ms = 2000u;
    cfg->idle_sleep_ms = 5000u;
    cfg->low_battery_pct = 20u;
}

bool fob_core_init(fob_core_t *core, const fob_core_cfg_t *cfg)
{
    fob_key_cfg_t key_cfg[FOB_KEY_COUNT];
    fob_persist_t p;
    uint32_t now;
    uint8_t i;

    if ((core == NULL) || (cfg == NULL) || (cfg->port == NULL)) {
        return false;
    }
    if ((cfg->port->now_ms == NULL) || (cfg->port->key_mask == NULL) ||
        (cfg->port->link_start == NULL) || (cfg->port->link_stop == NULL) ||
        (cfg->port->tx == NULL)) {
        return false;
    }

    memset(core, 0, sizeof(*core));
    core->cfg = *cfg;
    core->ui.binding = FOB_BINDING_NONE;
    core->ui.link = FOB_LINK_DOWN;
    core->ui.protection = FOB_PROTECTION_UNKNOWN;
    core->ui.pairing_window = false;
    core->ui.busy = false;
    core->ui.battery_pct = 100u;
    core->battery = 100u;
    core->pre_alarm = FOB_PROTECTION_UNKNOWN;
    core->phase = FOB_PHASE_IDLE;

    now = cfg->port->now_ms();
    core->last_activity = now;
    for (i = 0u; i < (uint8_t)(FOB_CMD_CLEAR_ALARM + 1); i++) {
        core->last_cmd_at[i] = now - cfg->repeat_guard_ms;
    }

    /* 读取持久化状态 */
    if (cfg->port->store_read != NULL) {
        memset(&p, 0, sizeof(p));
        if (cfg->port->store_read(FOB_STORE_KEY, &p, sizeof(p)) &&
            (p.magic == FOB_PERSIST_MAGIC) &&
            (p.version == FOB_PERSIST_VERSION)) {
            core->bound = (p.bound != 0u);
            core->seq = p.seq;
            if (p.protection <= (uint8_t)FOB_PROTECTION_ALARM) {
                core->ui.protection = (fob_protection_t)p.protection;
            }
        }
    }
    core->ui.binding = core->bound ? FOB_BINDING_BOUND : FOB_BINDING_NONE;

    if (cfg->port->battery_pct != NULL) {
        core->battery = cfg->port->battery_pct();
        core->ui.battery_pct = core->battery;
    }

    for (i = 0u; i < (uint8_t)FOB_KEY_COUNT; i++) {
        key_cfg[i].debounce_ms = cfg->debounce_ms;
        key_cfg[i].long_ms = cfg->key_long_ms[i];
        key_cfg[i].very_long_ms = cfg->key_very_long_ms[i];
    }
    fob_key_init(&core->keys, key_cfg, key_cb, core);

    return true;
}

void fob_core_tick(fob_core_t *core)
{
    uint32_t now;
    uint32_t mask;

    if ((core == NULL) || (core->cfg.port == NULL)) {
        return;
    }

    now = core->cfg.port->now_ms();
    mask = core->cfg.port->key_mask();
    fob_key_update(&core->keys, now, mask);

    if (core->pairing && time_reached(now, core->pairing_deadline)) {
        core->pairing = false;
        core->ui.pairing_window = false;
        if (core->we_started_link) {
            core->cfg.port->link_stop();
            core->we_started_link = false;
            core->ui.link = FOB_LINK_DOWN;
        }
    }

    switch (core->phase) {
    case FOB_PHASE_LINKING:
    case FOB_PHASE_WAIT_ACK:
        if (time_reached(now, core->deadline)) {
            retry_or_fail(core, now);
        }
        break;
    case FOB_PHASE_LINK_HOLD:
        if (time_reached(now, core->deadline)) {
            core->phase = FOB_PHASE_IDLE;
            if (core->we_started_link) {
                core->cfg.port->link_stop();
                core->we_started_link = false;
                core->ui.link = FOB_LINK_DOWN;
            }
        }
        break;
    case FOB_PHASE_IDLE:
    default:
        break;
    }

    if ((core->cfg.idle_sleep_ms > 0u) && !core->idle_notified) {
        bool active = command_active(core) || core->pairing ||
                      (core->ui.link != FOB_LINK_DOWN) || (mask != 0u);
        if (!active &&
            time_reached(now, core->last_activity + core->cfg.idle_sleep_ms)) {
            core->idle_notified = true;
            if (core->cfg.port->idle != NULL) {
                core->cfg.port->idle();
            }
        }
    }
}

void fob_core_on_link(fob_core_t *core, fob_link_state_t state)
{
    uint32_t now;

    if ((core == NULL) || (core->cfg.port == NULL)) {
        return;
    }

    now = core->cfg.port->now_ms();
    core->ui.link = state;
    core->last_activity = now;
    core->idle_notified = false;

    if (state == FOB_LINK_UP) {
        if (core->phase == FOB_PHASE_LINKING) {
            send_command(core, now);
        }
    } else if (state == FOB_LINK_DOWN) {
        if ((core->phase == FOB_PHASE_LINKING) ||
            (core->phase == FOB_PHASE_WAIT_ACK)) {
            retry_or_fail(core, now);
        } else if (core->phase == FOB_PHASE_LINK_HOLD) {
            core->phase = FOB_PHASE_IDLE;
            core->we_started_link = false;
        } else {
            /* 已无进行中的命令 */
        }
    } else {
        /* CONNECTING，无需处理 */
    }
}

void fob_core_on_bound(fob_core_t *core)
{
    uint32_t now;
    bool keep_link;

    if ((core == NULL) || (core->cfg.port == NULL)) {
        return;
    }

    now = core->cfg.port->now_ms();
    core->bound = true;
    core->ui.binding = FOB_BINDING_BOUND;
    core->pairing = false;
    core->ui.pairing_window = false;
    core->cmd = FOB_CMD_NONE;
    core->ui.busy = false;
    core->phase = FOB_PHASE_IDLE;

    /* 配对连接是我们自己发起的，绑定后先别断：
     * 给主机时间做服务发现、订阅和状态同步 */
    keep_link = core->we_started_link &&
                (core->ui.link != FOB_LINK_DOWN);
    core->we_started_link = false;

    persist(core);
    ind(core, FOB_IND_PAIR_OK, 0u);

    if (keep_link) {
        core->phase = FOB_PHASE_LINK_HOLD;
        core->deadline = now + core->cfg.pair_hold_ms;
        core->we_started_link = true; /* 到时由业务断开 */
    }
    core->last_activity = now;
    core->idle_notified = false;
}

static void apply_state(fob_core_t *core, uint8_t protection, uint8_t battery)
{
    if (protection > (uint8_t)FOB_PROTECTION_ALARM) {
        return;
    }
    if (battery <= 100u) {
        core->ui.battery_pct = battery;
        core->battery = battery;
    }
    if (core->ui.protection == (fob_protection_t)protection) {
        return;
    }

    if ((protection == (uint8_t)FOB_PROTECTION_ALARM) &&
        (core->ui.protection != FOB_PROTECTION_ALARM)) {
        core->pre_alarm = core->ui.protection;
    }
    core->ui.protection = (fob_protection_t)protection;
    persist(core);

    if (core->phase == FOB_PHASE_IDLE) {
        if (protection == (uint8_t)FOB_PROTECTION_ARMED) {
            ind(core, FOB_IND_STATE_ARMED, 0u);
        } else if (protection == (uint8_t)FOB_PROTECTION_DISARMED) {
            ind(core, FOB_IND_STATE_DISARMED, 0u);
        } else if (protection == (uint8_t)FOB_PROTECTION_ALARM) {
            ind(core, FOB_IND_STATE_ALARM, 0u);
        } else {
            /* UNKNOWN：不提示 */
        }
    }
}

void fob_core_on_rx(fob_core_t *core, const uint8_t *data, uint16_t len)
{
    fob_proto_frame_t f;
    uint32_t now;

    if ((core == NULL) || (core->cfg.port == NULL) || (data == NULL)) {
        return;
    }
    if (fob_proto_parse(data, len, &f) != 0) {
        return;
    }

    now = core->cfg.port->now_ms();
    core->last_activity = now;
    core->idle_notified = false;

    if (f.type == FOB_FRAME_ACK) {
        if (core->phase != FOB_PHASE_WAIT_ACK) {
            return;
        }
        if ((core->cmd == FOB_CMD_NONE) ||
            (f.u.ack.opcode != (uint8_t)core->cmd) ||
            (f.u.ack.seq != core->cmd_seq)) {
            return; /* 过期或不匹配的回执 */
        }
        if (f.u.ack.result == (uint8_t)FOB_ACK_OK) {
            apply_ack(core);
            indicate_cmd_ok(core);
            finish_command(core, now, true);
        } else {
            ind(core, FOB_IND_ERR_REJECTED, f.u.ack.result);
            finish_command(core, now, false);
        }
        return;
    }

    if (f.type == FOB_FRAME_STATE) {
        apply_state(core, f.u.state.protection, f.u.state.battery);
    }
}

const fob_ui_state_t *fob_core_state(const fob_core_t *core)
{
    if (core == NULL) {
        return NULL;
    }
    return &core->ui;
}
