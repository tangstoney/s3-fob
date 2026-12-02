/*
 * 主机侧业务单元测试
 *
 * 用假时钟 + 假链路 + 假 LED 驱动 fob_core，验证业务规则。
 * 构建方式见同目录 build.bat / Makefile。
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "fob_core.h"
#include "fob_proto.h"

#define MAX_IND 64u

static int g_failures;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);      \
            g_failures++;                                                 \
        }                                                                 \
    } while (0)

/* ---------------- 假平台 ---------------- */

typedef struct {
    uint32_t now;
    uint32_t key_mask;
    bool link_pairing;
    uint32_t link_starts;
    uint32_t link_stops;
    uint32_t bond_clears;
    uint8_t last_tx[32];
    uint16_t last_tx_len;
    uint32_t tx_count;
    fob_indication_t inds[MAX_IND];
    uint8_t ind_aux[MAX_IND];
    uint32_t ind_count;
    uint32_t idle_count;
    uint8_t battery;
    bool store_valid;
    uint8_t store[64];
    size_t store_len;
} fake_t;

static fake_t g;
static fob_port_t g_port;
static fob_core_cfg_t g_cfg;
static fob_core_t g_core;

static uint32_t fake_now_ms(void)
{
    return g.now;
}

static uint32_t fake_key_mask(void)
{
    return g.key_mask;
}

static bool fake_link_start(bool pairing)
{
    g.link_pairing = pairing;
    g.link_starts++;
    return true;
}

static void fake_link_stop(void)
{
    g.link_stops++;
}

static void fake_bond_clear(void)
{
    g.bond_clears++;
}

static bool fake_tx(const uint8_t *data, uint16_t len)
{
    if ((data == NULL) || (len > (uint16_t)sizeof(g.last_tx))) {
        return false;
    }
    memcpy(g.last_tx, data, len);
    g.last_tx_len = len;
    g.tx_count++;
    return true;
}

static void fake_indicate(fob_indication_t ind, uint8_t aux)
{
    if (g.ind_count < MAX_IND) {
        g.inds[g.ind_count] = ind;
        g.ind_aux[g.ind_count] = aux;
        g.ind_count++;
    }
}

static bool fake_store_read(uint32_t key, void *buf, size_t len)
{
    if (!g.store_valid || (key != FOB_STORE_KEY) || (len > g.store_len)) {
        return false;
    }
    memcpy(buf, g.store, len);
    return true;
}

static bool fake_store_write(uint32_t key, const void *buf, size_t len)
{
    if ((key != FOB_STORE_KEY) || (len > sizeof(g.store))) {
        return false;
    }
    memcpy(g.store, buf, len);
    g.store_len = len;
    g.store_valid = true;
    return true;
}

static uint8_t fake_battery(void)
{
    return g.battery;
}

static void fake_idle(void)
{
    g.idle_count++;
}

static void reset_counters(void)
{
    g.link_pairing = false;
    g.link_starts = 0u;
    g.link_stops = 0u;
    g.bond_clears = 0u;
    g.tx_count = 0u;
    g.last_tx_len = 0u;
    g.ind_count = 0u;
    g.idle_count = 0u;
    memset(g.last_tx, 0, sizeof(g.last_tx));
    memset(g.inds, 0, sizeof(g.inds));
    memset(g.ind_aux, 0, sizeof(g.ind_aux));
}

static void setup(void)
{
    memset(&g, 0, sizeof(g));
    g.battery = 100u;

    memset(&g_port, 0, sizeof(g_port));
    g_port.now_ms = fake_now_ms;
    g_port.key_mask = fake_key_mask;
    g_port.link_start = fake_link_start;
    g_port.link_stop = fake_link_stop;
    g_port.bond_clear = fake_bond_clear;
    g_port.tx = fake_tx;
    g_port.indicate = fake_indicate;
    g_port.store_read = fake_store_read;
    g_port.store_write = fake_store_write;
    g_port.battery_pct = fake_battery;
    g_port.idle = fake_idle;

    fob_core_default_cfg(&g_cfg);
    g_cfg.port = &g_port;
    CHECK(fob_core_init(&g_core, &g_cfg));
}

static void setup_bound(fob_protection_t prot)
{
    uint8_t buf[FOB_FRAME_STATE_LEN];
    uint16_t len;

    setup();
    fob_core_on_bound(&g_core);
    len = fob_proto_build_state((uint8_t)prot, 100u, 0u, buf);
    fob_core_on_rx(&g_core, buf, len);
    reset_counters();
}

static void run_ms(uint32_t ms)
{
    uint32_t elapsed;

    for (elapsed = 0u; elapsed < ms; elapsed += 10u) {
        g.now += 10u;
        fob_core_tick(&g_core);
    }
}

static void press(fob_key_id_t key, uint32_t hold_ms)
{
    uint32_t bit = (uint32_t)1u << (uint32_t)key;

    g.key_mask |= bit;
    run_ms(hold_ms);
    g.key_mask &= ~bit;
    run_ms(50u);
}

static void link_up(void)
{
    fob_core_on_link(&g_core, FOB_LINK_UP);
}

static int last_tx_frame(fob_proto_frame_t *f)
{
    return fob_proto_parse(g.last_tx, g.last_tx_len, f);
}

static void send_ack(uint8_t opcode, uint16_t seq, uint8_t result)
{
    uint8_t buf[FOB_FRAME_ACK_LEN];
    uint16_t len;

    len = fob_proto_build_ack(opcode, seq, result, buf);
    fob_core_on_rx(&g_core, buf, len);
}

static void send_state(uint8_t protection, uint8_t battery)
{
    uint8_t buf[FOB_FRAME_STATE_LEN];
    uint16_t len;

    len = fob_proto_build_state(protection, battery, 0u, buf);
    fob_core_on_rx(&g_core, buf, len);
}

static bool saw_ind(fob_indication_t ind)
{
    uint32_t i;

    for (i = 0u; i < g.ind_count; i++) {
        if (g.inds[i] == ind) {
            return true;
        }
    }
    return false;
}

/* ---------------- 测试 ---------------- */

static void test_proto(void)
{
    uint8_t buf[16];
    fob_proto_frame_t f;
    uint16_t len;

    printf("test_proto\n");

    len = fob_proto_build_cmd((uint8_t)FOB_CMD_ARM, 0x1234u, buf);
    CHECK(len == FOB_FRAME_CMD_LEN);
    CHECK(fob_proto_parse(buf, len, &f) == 0);
    CHECK(f.type == FOB_FRAME_CMD);
    CHECK(f.u.cmd.opcode == (uint8_t)FOB_CMD_ARM);
    CHECK(f.u.cmd.seq == 0x1234u);

    buf[6] ^= 0xFFu;
    CHECK(fob_proto_parse(buf, len, &f) != 0);

    len = fob_proto_build_ack((uint8_t)FOB_CMD_PANIC, 0xBEEFu,
                              (uint8_t)FOB_ACK_OK, buf);
    CHECK(fob_proto_parse(buf, len, &f) == 0);
    CHECK(f.type == FOB_FRAME_ACK);
    CHECK(f.u.ack.opcode == (uint8_t)FOB_CMD_PANIC);
    CHECK(f.u.ack.seq == 0xBEEFu);
    CHECK(f.u.ack.result == (uint8_t)FOB_ACK_OK);

    len = fob_proto_build_state((uint8_t)FOB_PROTECTION_ALARM, 88u, 0u, buf);
    CHECK(fob_proto_parse(buf, len, &f) == 0);
    CHECK(f.type == FOB_FRAME_STATE);
    CHECK(f.u.state.protection == (uint8_t)FOB_PROTECTION_ALARM);
    CHECK(f.u.state.battery == 88u);
}

static void test_unbound_ignored(void)
{
    printf("test_unbound_ignored\n");
    setup();
    reset_counters();

    press(FOB_KEY_ARM, 100u);

    CHECK(g.link_starts == 0u);
    CHECK(g.tx_count == 0u);
    CHECK(saw_ind(FOB_IND_ERR_UNBOUND));
    CHECK(!g_core.ui.busy);
}

static void test_arm_success(void)
{
    fob_proto_frame_t f;

    printf("test_arm_success\n");
    setup_bound(FOB_PROTECTION_DISARMED);

    press(FOB_KEY_ARM, 100u);

    CHECK(g.link_starts == 1u);
    CHECK(!g.link_pairing);
    CHECK(g_core.phase == FOB_PHASE_LINKING);
    CHECK(g_core.ui.busy);

    link_up();
    CHECK(g.tx_count == 1u);
    CHECK(last_tx_frame(&f) == 0);
    CHECK(f.u.cmd.opcode == (uint8_t)FOB_CMD_ARM);

    send_ack((uint8_t)FOB_CMD_ARM, f.u.cmd.seq, (uint8_t)FOB_ACK_OK);

    CHECK(saw_ind(FOB_IND_ARM_OK));
    CHECK(g_core.ui.protection == FOB_PROTECTION_ARMED);
    CHECK(!g_core.ui.busy);

    run_ms(2100u);
    CHECK(g.link_stops == 1u);
    CHECK(g_core.ui.link == FOB_LINK_DOWN);
}

static void test_invalid_state(void)
{
    printf("test_invalid_state\n");
    setup_bound(FOB_PROTECTION_ARMED);

    press(FOB_KEY_ARM, 100u);

    CHECK(g.link_starts == 0u);
    CHECK(g.tx_count == 0u);
    CHECK(saw_ind(FOB_IND_ERR_INVALID_STATE));
}

static void test_no_ack_retries(void)
{
    printf("test_no_ack_retries\n");
    setup_bound(FOB_PROTECTION_DISARMED);

    press(FOB_KEY_ARM, 100u);
    link_up();
    CHECK(g.tx_count == 1u);

    run_ms(600u);
    CHECK(g.tx_count == 2u);

    run_ms(600u);
    CHECK(g.tx_count == 3u);

    run_ms(600u);
    CHECK(saw_ind(FOB_IND_ERR_NO_ACK));
    CHECK(!g_core.ui.busy);
}

static void test_ack_rejected(void)
{
    fob_proto_frame_t f;

    printf("test_ack_rejected\n");
    setup_bound(FOB_PROTECTION_DISARMED);

    press(FOB_KEY_ARM, 100u);
    link_up();
    CHECK(last_tx_frame(&f) == 0);
    send_ack((uint8_t)FOB_CMD_ARM, f.u.cmd.seq,
             (uint8_t)FOB_ACK_REJECTED_STATE);

    CHECK(saw_ind(FOB_IND_ERR_REJECTED));
    CHECK(g_core.ui.protection == FOB_PROTECTION_DISARMED);
    CHECK(!g_core.ui.busy);
}

static void test_disarm_from_alarm(void)
{
    fob_proto_frame_t f;

    printf("test_disarm_from_alarm\n");
    setup_bound(FOB_PROTECTION_DISARMED);
    send_state((uint8_t)FOB_PROTECTION_ALARM, 100u);
    reset_counters();

    press(FOB_KEY_DISARM, 100u);
    link_up();
    CHECK(last_tx_frame(&f) == 0);
    CHECK(f.u.cmd.opcode == (uint8_t)FOB_CMD_DISARM);
    send_ack((uint8_t)FOB_CMD_DISARM, f.u.cmd.seq, (uint8_t)FOB_ACK_OK);

    CHECK(saw_ind(FOB_IND_DISARM_OK));
    CHECK(g_core.ui.protection == FOB_PROTECTION_DISARMED);
}

static void test_panic_long_press(void)
{
    fob_proto_frame_t f;

    printf("test_panic_long_press\n");
    setup_bound(FOB_PROTECTION_DISARMED);

    /* 短按 PANIC 不应有任何动作 */
    press(FOB_KEY_PANIC, 200u);
    CHECK(g.link_starts == 0u);
    CHECK(g.tx_count == 0u);

    /* 长按 2s 触发 PANIC */
    press(FOB_KEY_PANIC, 2100u);
    CHECK(g.link_starts == 1u);
    link_up();
    CHECK(g.tx_count == 1u);
    CHECK(last_tx_frame(&f) == 0);
    CHECK(f.u.cmd.opcode == (uint8_t)FOB_CMD_PANIC);
    send_ack((uint8_t)FOB_CMD_PANIC, f.u.cmd.seq, (uint8_t)FOB_ACK_OK);

    CHECK(saw_ind(FOB_IND_PANIC_SENT));
    CHECK(g_core.ui.protection == FOB_PROTECTION_ALARM);
}

static void test_clear_alarm_restores_armed(void)
{
    fob_proto_frame_t f;

    printf("test_clear_alarm_restores_armed\n");
    setup_bound(FOB_PROTECTION_ARMED);
    send_state((uint8_t)FOB_PROTECTION_ALARM, 100u);
    reset_counters();

    press(FOB_KEY_CLEAR_ALARM, 100u);
    link_up();
    CHECK(last_tx_frame(&f) == 0);
    send_ack((uint8_t)FOB_CMD_CLEAR_ALARM, f.u.cmd.seq, (uint8_t)FOB_ACK_OK);

    CHECK(saw_ind(FOB_IND_CLEAR_OK));
    CHECK(g_core.ui.protection == FOB_PROTECTION_ARMED);
}

static void test_state_notify(void)
{
    printf("test_state_notify\n");
    setup_bound(FOB_PROTECTION_UNKNOWN);
    reset_counters();

    send_state((uint8_t)FOB_PROTECTION_ARMED, 90u);
    CHECK(g_core.ui.protection == FOB_PROTECTION_ARMED);
    CHECK(g_core.ui.battery_pct == 90u);
    CHECK(saw_ind(FOB_IND_STATE_ARMED));

    send_state((uint8_t)FOB_PROTECTION_ALARM, 90u);
    CHECK(g_core.ui.protection == FOB_PROTECTION_ALARM);
    CHECK(saw_ind(FOB_IND_STATE_ALARM));

    send_state((uint8_t)FOB_PROTECTION_DISARMED, 89u);
    CHECK(g_core.ui.protection == FOB_PROTECTION_DISARMED);
    CHECK(g_core.ui.battery_pct == 89u);
    CHECK(saw_ind(FOB_IND_STATE_DISARMED));
}

static void test_pairing(void)
{
    printf("test_pairing\n");
    setup();
    reset_counters();

    press(FOB_KEY_PAIR, 3100u);

    CHECK(g.link_starts == 1u);
    CHECK(g.link_pairing);
    CHECK(g_core.ui.pairing_window);
    CHECK(saw_ind(FOB_IND_PAIRING));

    fob_core_on_bound(&g_core);

    CHECK(g_core.ui.binding == FOB_BINDING_BOUND);
    CHECK(saw_ind(FOB_IND_PAIR_OK));
    CHECK(!g_core.ui.pairing_window);
    CHECK(g.link_stops == 0u);           /* 绑定后先保持连接 */
    CHECK(g_core.phase == FOB_PHASE_LINK_HOLD);

    run_ms(g_cfg.pair_hold_ms + 100u);

    CHECK(g.link_stops == 1u);           /* 保持时间到再断开 */
    CHECK(g_core.ui.link == FOB_LINK_DOWN);
}

static void test_bound_pair_ignored(void)
{
    printf("test_bound_pair_ignored\n");
    setup_bound(FOB_PROTECTION_DISARMED);

    press(FOB_KEY_PAIR, 3100u);

    CHECK(g.link_starts == 0u);
    CHECK(!g_core.ui.pairing_window);
    CHECK(g_core.ui.binding == FOB_BINDING_BOUND);
}

static void test_unbind(void)
{
    printf("test_unbind\n");
    setup_bound(FOB_PROTECTION_ARMED);
    reset_counters();

    press(FOB_KEY_PAIR, 10100u);

    CHECK(g.bond_clears == 1u);
    CHECK(g_core.ui.binding == FOB_BINDING_NONE);
    CHECK(g_core.ui.protection == FOB_PROTECTION_UNKNOWN);
    CHECK(saw_ind(FOB_IND_UNBOUND_OK));
    CHECK(g_core.ui.pairing_window);
    CHECK(g.link_starts == 1u);
    CHECK(g.link_pairing);
}

static void test_panic_preempts_command(void)
{
    fob_proto_frame_t f;

    printf("test_panic_preempts_command\n");
    setup();
    g_cfg.ack_timeout_ms = 3000u;
    g_cfg.ack_retries = 0u;
    CHECK(fob_core_init(&g_core, &g_cfg));
    fob_core_on_bound(&g_core);
    send_state((uint8_t)FOB_PROTECTION_DISARMED, 100u);
    reset_counters();

    press(FOB_KEY_ARM, 100u);
    link_up();
    CHECK(g.tx_count == 1u);
    CHECK(g_core.phase == FOB_PHASE_WAIT_ACK);

    /* ARM 还在等回执时，长按 PANIC 抢占 */
    g.key_mask |= (uint32_t)1u << (uint32_t)FOB_KEY_PANIC;
    run_ms(2100u);
    g.key_mask &= ~((uint32_t)1u << (uint32_t)FOB_KEY_PANIC);
    run_ms(50u);

    CHECK(g.tx_count == 2u);
    CHECK(last_tx_frame(&f) == 0);
    CHECK(f.u.cmd.opcode == (uint8_t)FOB_CMD_PANIC);

    send_ack((uint8_t)FOB_CMD_PANIC, f.u.cmd.seq, (uint8_t)FOB_ACK_OK);
    CHECK(saw_ind(FOB_IND_PANIC_SENT));
    CHECK(g_core.ui.protection == FOB_PROTECTION_ALARM);
}

static void test_link_failure(void)
{
    printf("test_link_failure\n");
    setup_bound(FOB_PROTECTION_DISARMED);

    press(FOB_KEY_ARM, 100u);
    CHECK(g.link_starts == 1u);

    fob_core_on_link(&g_core, FOB_LINK_DOWN);
    CHECK(g.link_starts == 2u);
    fob_core_on_link(&g_core, FOB_LINK_DOWN);
    CHECK(g.link_starts == 3u);
    fob_core_on_link(&g_core, FOB_LINK_DOWN);

    CHECK(saw_ind(FOB_IND_ERR_NO_LINK));
    CHECK(!g_core.ui.busy);
    CHECK(g_core.ui.link == FOB_LINK_DOWN);
}

static void test_persist_reload(void)
{
    fob_proto_frame_t f;

    printf("test_persist_reload\n");
    setup_bound(FOB_PROTECTION_DISARMED);

    press(FOB_KEY_ARM, 100u);
    link_up();
    CHECK(last_tx_frame(&f) == 0);
    send_ack((uint8_t)FOB_CMD_ARM, f.u.cmd.seq, (uint8_t)FOB_ACK_OK);
    CHECK(g_core.seq == 1u);

    /* 重新初始化：绑定、状态、序号都应恢复 */
    memset(&g_core, 0, sizeof(g_core));
    CHECK(fob_core_init(&g_core, &g_cfg));
    CHECK(g_core.ui.binding == FOB_BINDING_BOUND);
    CHECK(g_core.ui.protection == FOB_PROTECTION_ARMED);
    CHECK(g_core.seq == 1u);

    reset_counters();
    press(FOB_KEY_DISARM, 100u);
    link_up();
    CHECK(last_tx_frame(&f) == 0);
    CHECK(f.u.cmd.opcode == (uint8_t)FOB_CMD_DISARM);
    CHECK(f.u.cmd.seq == 2u);
}

static void test_low_battery(void)
{
    printf("test_low_battery\n");
    setup_bound(FOB_PROTECTION_DISARMED);
    g.battery = 10u;

    press(FOB_KEY_ARM, 100u);

    CHECK(saw_ind(FOB_IND_LOW_BATTERY));
    CHECK(g.link_starts == 1u);
}

static void test_idle_sleep(void)
{
    printf("test_idle_sleep\n");
    setup_bound(FOB_PROTECTION_DISARMED);

    run_ms(5100u);
    CHECK(g.idle_count == 1u);

    run_ms(1000u);
    CHECK(g.idle_count == 1u);
}

int main(void)
{
    test_proto();
    test_unbound_ignored();
    test_arm_success();
    test_invalid_state();
    test_no_ack_retries();
    test_ack_rejected();
    test_disarm_from_alarm();
    test_panic_long_press();
    test_clear_alarm_restores_armed();
    test_state_notify();
    test_pairing();
    test_bound_pair_ignored();
    test_unbind();
    test_panic_preempts_command();
    test_link_failure();
    test_persist_reload();
    test_low_battery();
    test_idle_sleep();

    if (g_failures == 0) {
        printf("\nALL TESTS PASSED\n");
        return 0;
    }
    printf("\n%d CHECK(S) FAILED\n", g_failures);
    return 1;
}
