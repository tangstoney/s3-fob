/*
 * ble_fob.c - APR Fob 模拟端（NimBLE peripheral）
 *
 * 链路：广播 APR-fob000-<tail6>
 *       GATT 0xFFF0 / FFF1 Notify / FFF2 Write
 *       每个 BLE 包是 A6，data 内是 A5 逻辑帧
 * 命令：cmd0 身份、cmd3 调试 secret、cmd4 读 DP、cmd5 写 DP、cmd6 上报
 */
#include "ble_fob.h"

#include <stdio.h>
#include <string.h>

#include "board_led.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "fob_proto.h" /* 复用 CRC8 (poly 0x07) */
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "host/ble_att.h"
#include "host/ble_gap.h"
#include "host/ble_gatt.h"
#include "host/ble_hs.h"
#include "host/ble_hs_mbuf.h"
#include "host/ble_uuid.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

static const char *TAG = "ble_fob";

#define APR_PROTO_VERSION 0x10u
#define FOB_REPORT_PERIOD_MS 1000u /* 项目文档 5s；本次 demo 要求 1s */
#define FOB_CMD0_TIMEOUT_MS 20000u
#define FOB_A6_TIMEOUT_MS 10000u
#define FOB_A6_MAX_DATA 512u
#define FOB_A5_MAX (5u + 240u)

#define DPID_BATT 0x01u
#define DPID_LINK 0x02u
#define DPID_BTN 0x03u
#define DPID_ARM 0x04u
#define DPID_FW 0x05u
#define DPID_ARM_CMD 0x20u

/* 调试万能 secret */
static const uint8_t s_secret[16] = {
    0x3B, 0x7E, 0x1D, 0x9A, 0x5C, 0x04, 0xF2, 0x8E,
    0x6D, 0x8B, 0x0A, 0x47, 0xC2, 0xF9, 0xE5, 0x13
};

/* demo 自己生成的 device_id，尾 3 字节 = e9 c2 5b */
static const uint8_t s_device_id[16] = {
    0xE5, 0xD2, 0xA7, 0xC1, 0x9F, 0x4B, 0x4C, 0x38,
    0x8A, 0x62, 0xD0, 0xB3, 0xF7, 0xE9, 0xC2, 0x5B
};

static const uint8_t s_fw[3] = {FOB_FW_MAJOR, FOB_FW_MINOR, FOB_FW_PATCH};

/* ---------------- 广播数据 ---------------- */

static char s_name[18];
static uint8_t s_adv[31];
static uint8_t s_rsp[8];

static void build_adv_data(void)
{
    uint8_t i;
    uint8_t *p;

    /* APR-fob000-e9c25b：4 + 6 + 1 + 6 = 17 */
    (void)snprintf(s_name, sizeof(s_name), "APR-%s-%02x%02x%02x",
                   FOB_PRODUCT_ID, s_device_id[13], s_device_id[14],
                   s_device_id[15]);

    p = s_adv;
    *p++ = 0x02; /* Flags */
    *p++ = 0x01;
    *p++ = 0x06;
    *p++ = 0x03; /* 16-bit Service UUID complete */
    *p++ = 0x03;
    *p++ = 0xF0;
    *p++ = 0xFF;
    *p++ = 0x12; /* Complete local name */
    *p++ = 0x09;
    for (i = 0u; i < 17u; i++) {
        *p++ = (uint8_t)s_name[i];
    }
    *p++ = 0x04; /* 0xFFF4 state service data */
    *p++ = 0x16;
    *p++ = 0xF4;
    *p++ = 0xFF;
    *p++ = (uint8_t)(FOB_STATE | (0u << 4)); /* state=0x02, battery */

    s_rsp[0] = 0x07; /* 0xFFF3 protocol/fw/platform */
    s_rsp[1] = 0x16;
    s_rsp[2] = 0xF3;
    s_rsp[3] = 0xFF;
    s_rsp[4] = APR_PROTO_VERSION;
    s_rsp[5] = FOB_FW_MAJOR;
    s_rsp[6] = FOB_FW_MINOR;
    s_rsp[7] = FOB_PLATFORM;
}

/* ---------------- 模拟状态 ---------------- */

static volatile uint8_t s_batt = 0u; /* 0 满 / 1 良好 / 2 低 */
static volatile uint8_t s_link = 0u; /* 0 未连 / 1 已连 */
static volatile uint8_t s_btn = 0u;
static volatile uint8_t s_arm = 0u;

static volatile bool s_connected;
static volatile bool s_subscribed;
static volatile bool s_authed;
static volatile bool s_cmd0_seen;
static volatile bool s_synced;

static uint16_t s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static uint8_t s_own_addr_type;
static uint32_t s_connect_ms;
static uint32_t s_last_report_ms;
static uint8_t s_report_seq = 0x80u;
static uint16_t s_notify_val_handle;
static uint16_t s_write_val_handle;

/* A6 重组（与 Hub 相同：按到达顺序拼接，10s 超时） */
static portMUX_TYPE s_rx_lock = portMUX_INITIALIZER_UNLOCKED;
static uint8_t s_rx_buf[FOB_A6_MAX_DATA];
static uint16_t s_rx_len;
static uint32_t s_rx_last_ms;
static bool s_rx_active;

/* ---------------- CRC / 工具 ---------------- */

static uint8_t crc8(const uint8_t *p, uint16_t n)
{
    return fob_proto_crc8(p, n);
}

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

/* ---------------- GATT ---------------- */

static const ble_uuid16_t s_svc_uuid = BLE_UUID16_INIT(0xFFF0);
static const ble_uuid16_t s_notify_uuid = BLE_UUID16_INIT(0xFFF1);
static const ble_uuid16_t s_write_uuid = BLE_UUID16_INIT(0xFFF2);

static void apr_a6_feed(const uint8_t *data, uint16_t len);

static int gatt_access(uint16_t conn_handle, uint16_t attr_handle,
                       struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn_handle;
    (void)arg;

    if ((ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR) &&
        (attr_handle == s_write_val_handle)) {
        uint16_t len = OS_MBUF_PKTLEN(ctxt->om);
        uint8_t buf[256];

        if ((len == 0u) || (len > (uint16_t)sizeof(buf))) {
            return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
        }
        if (ble_hs_mbuf_to_flat(ctxt->om, buf, (uint16_t)sizeof(buf),
                                &len) != 0) {
            return BLE_ATT_ERR_UNLIKELY;
        }
        apr_a6_feed(buf, len);
        return 0;
    }

    return BLE_ATT_ERR_UNLIKELY;
}

static const struct ble_gatt_svc_def s_svcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &s_svc_uuid.u,
        .characteristics = (const struct ble_gatt_chr_def[]) {
            {
                .uuid = &s_notify_uuid.u,
                .access_cb = gatt_access,
                .flags = BLE_GATT_CHR_F_NOTIFY,
                .val_handle = &s_notify_val_handle,
            },
            {
                .uuid = &s_write_uuid.u,
                .access_cb = gatt_access,
                .flags = BLE_GATT_CHR_F_WRITE |
                         BLE_GATT_CHR_F_WRITE_NO_RSP,
                .val_handle = &s_write_val_handle,
            },
            {
                0,
            },
        },
    },
    {
        0,
    },
};

/* ---------------- 发送 A6/A5 ---------------- */

static uint16_t frag_size(void)
{
    uint16_t mtu = ble_att_mtu(s_conn_handle);
    uint16_t f;

    if (mtu < 23u) {
        mtu = 23u;
    }
    f = (uint16_t)(mtu - 6u);
    if (f < 17u) {
        f = 17u;
    } else if (f > 241u) {
        f = 241u;
    }
    return f;
}

static bool apr_send(uint8_t seq, uint8_t cmd, const uint8_t *payload,
                     uint8_t len)
{
    uint8_t a5[FOB_A5_MAX + 1u];
    uint8_t pkt[245];
    uint16_t a5_len;
    uint16_t f;
    uint16_t off;
    uint16_t n;
    uint16_t i;

    if (!s_connected || (s_conn_handle == BLE_HS_CONN_HANDLE_NONE) ||
        !s_subscribed) {
        ESP_LOGW(TAG, "drop tx cmd=0x%02x: no link/notify", cmd);
        return false;
    }
    if (len > 240u) {
        return false;
    }

    a5[0] = 0xA5u;
    a5[1] = seq;
    a5[2] = cmd;
    a5[3] = len;
    if (len != 0u) {
        memcpy(&a5[4], payload, len);
    }
    a5_len = (uint16_t)(5u + len);
    a5[a5_len - 1u] = crc8(a5, (uint16_t)(a5_len - 1u));

    f = frag_size();
    n = (uint16_t)((a5_len + f - 1u) / f);

    for (i = 0u; i < n; i++) {
        uint16_t chunk;
        struct os_mbuf *om;

        off = (uint16_t)(i * f);
        chunk = (uint16_t)(a5_len - off);
        if (chunk > f) {
            chunk = f;
        }
        pkt[0] = 0xA6u;
        pkt[1] = (uint8_t)(i | ((i == (uint16_t)(n - 1u)) ? 0x80u : 0u));
        memcpy(&pkt[2], &a5[off], chunk);
        pkt[2 + chunk] = crc8(pkt, (uint16_t)(2u + chunk));

        om = ble_hs_mbuf_from_flat(pkt, (uint16_t)(3u + chunk));
        if (om == NULL) {
            return false;
        }
        if (ble_gatts_notify_custom(s_conn_handle, s_notify_val_handle,
                                    om) != 0) {
            ESP_LOGW(TAG, "notify failed, frag %u", i);
            return false;
        }
    }
    return true;
}

/* ---------------- DP 编解码 ---------------- */

static bool dp_get(uint8_t dpid, const uint8_t **val, uint8_t *n)
{
    static uint8_t byte;

    switch (dpid) {
    case DPID_BATT:
        byte = s_batt;
        *val = &byte;
        *n = 1u;
        return true;
    case DPID_LINK:
        byte = s_link;
        *val = &byte;
        *n = 1u;
        return true;
    case DPID_BTN:
        byte = s_btn;
        *val = &byte;
        *n = 1u;
        return true;
    case DPID_ARM:
        byte = s_arm;
        *val = &byte;
        *n = 1u;
        return true;
    case DPID_FW:
        *val = s_fw;
        *n = 3u;
        return true;
    case DPID_ARM_CMD:
        byte = s_arm;
        *val = &byte;
        *n = 1u;
        return true;
    default:
        return false;
    }
}

static uint16_t dp_put(uint8_t *out, uint8_t dpid, const uint8_t *val,
                       uint8_t n)
{
    out[0] = dpid;
    out[1] = (uint8_t)(n + 1u);
    memcpy(&out[2], val, n);
    return (uint16_t)(n + 2u);
}

/* ---------------- 命令处理 ---------------- */

static void apr_send_cmd0(uint8_t seq, const uint8_t *p, uint8_t len)
{
    uint8_t rsp[38];

    if (len != 24u) {
        ESP_LOGW(TAG, "cmd0 bad len %u", len);
        return;
    }
    if ((memcmp(&p[14], "APR-fob000", 10u) != 0) &&
        (memcmp(&p[14], "APR-debug0", 10u) != 0)) {
        ESP_LOGW(TAG, "cmd0 bad app id");
        (void)ble_gap_terminate(s_conn_handle,
                                BLE_ERR_REM_USER_CONN_TERM);
        return;
    }

    memcpy(&rsp[0], &p[0], 4u); /* nonce */
    memcpy(&rsp[4], s_device_id, 16u);
    memcpy(&rsp[20], FOB_PRODUCT_ID, 6u);
    memcpy(&rsp[26], FOB_CUSTOMER_ID, 6u);
    rsp[32] = FOB_PLATFORM;
    rsp[33] = FOB_FW_MAJOR;
    rsp[34] = FOB_FW_MINOR;
    rsp[35] = FOB_FW_PATCH;
    rsp[36] = FOB_STATE;
    rsp[37] = FOB_OTA_STATE;

    s_cmd0_seen = true;
    esp_rom_printf("FOB_CMD0\r\n");
    (void)apr_send(seq, 0x80u, rsp, sizeof(rsp));
    ESP_LOGI(TAG, "cmd0 ok, name=%s", s_name);
}

static void apr_send_cmd3(uint8_t seq, const uint8_t *p, uint8_t len)
{
    uint8_t rsp = 0x01u;

    if ((len == 16u) && (memcmp(p, s_secret, 16u) == 0)) {
        rsp = 0x00u;
        s_authed = true;
        s_last_report_ms = now_ms();
        esp_rom_printf("FOB_CMD3_OK\r\n");
        ESP_LOGI(TAG, "cmd3 auth ok");
    } else {
        ESP_LOGW(TAG, "cmd3 auth failed");
    }
    (void)apr_send(seq, 0x83u, &rsp, 1u);
}

static void apr_send_cmd4(uint8_t seq, const uint8_t *p, uint8_t len)
{
    uint8_t cnt;
    uint8_t tlv[64];
    uint16_t n = 0u;
    uint8_t i;

    if (len < 1u) {
        return;
    }
    cnt = p[0];
    if ((cnt > 16u) || (len != (uint8_t)(1u + cnt))) {
        return;
    }

    if (cnt == 0u) {
        static const uint8_t all[] = {DPID_BATT, DPID_LINK, DPID_BTN,
                                      DPID_ARM, DPID_FW};
        for (i = 0u; i < (uint8_t)sizeof(all); i++) {
            const uint8_t *v;
            uint8_t vn;
            if (dp_get(all[i], &v, &vn)) {
                n = (uint16_t)(n + dp_put(&tlv[n], all[i], v, vn));
            }
        }
    } else {
        for (i = 0u; i < cnt; i++) {
            const uint8_t *v;
            uint8_t vn;
            if (dp_get(p[1 + i], &v, &vn)) {
                n = (uint16_t)(n + dp_put(&tlv[n], p[1 + i], v, vn));
            }
        }
    }

    (void)apr_send(seq, 0x84u, tlv, (uint8_t)n);
    ESP_LOGI(TAG, "cmd4 cnt=%u -> %u bytes tlv", cnt, (unsigned)n);
}

static void apr_send_cmd5(uint8_t seq, const uint8_t *p, uint8_t len)
{
    uint16_t i = 0u;
    uint8_t arm = 0u;
    uint8_t items = 0u;
    bool ok = true;

    while (i < len) {
        uint8_t dpid;
        uint8_t tlen;
        uint8_t vn;

        if ((uint16_t)(i + 2u) > len) {
            ok = false;
            break;
        }
        dpid = p[i];
        tlen = p[i + 1u];
        i = (uint16_t)(i + 2u);
        if ((tlen < 1u) || ((uint16_t)(i + tlen - 1u) > len)) {
            ok = false;
            break;
        }
        vn = (uint8_t)(tlen - 1u);
        if ((dpid == DPID_ARM_CMD) && (vn == 1u) && (p[i] <= 1u)) {
            arm = p[i];
        } else {
            ok = false;
            break;
        }
        i = (uint16_t)(i + vn);
        items++;
    }
    if (i != len) {
        ok = false;
    }

    if (ok && (items > 0u)) {
        s_arm = arm;
        if (s_arm != 0u) {
            board_led_indicate(FOB_IND_ARM_OK, 0u);
        } else {
            board_led_indicate(FOB_IND_DISARM_OK, 0u);
        }
        (void)apr_send(seq, 0x85u, p, len);
        ESP_LOGI(TAG, "arm_cmd=%u", s_arm);
    } else {
        (void)apr_send(seq, 0x85u, NULL, 0u);
        ESP_LOGW(TAG, "cmd5 rejected");
    }
}

static void apr_a5_handle(const uint8_t *a5, uint16_t a5_len)
{
    uint8_t seq;
    uint8_t cmd;
    uint8_t len;
    const uint8_t *payload;

    if ((a5_len < 5u) || (a5[0] != 0xA5u)) {
        return;
    }
    len = a5[3];
    if ((uint16_t)(5u + len) != a5_len) {
        return;
    }
    if (crc8(a5, (uint16_t)(a5_len - 1u)) != a5[a5_len - 1u]) {
        ESP_LOGW(TAG, "bad A5 crc");
        return;
    }

    seq = a5[1];
    cmd = a5[2];
    payload = &a5[4];

    switch (cmd) {
    case 0x00u:
        apr_send_cmd0(seq, payload, len);
        break;
    case 0x03u:
        apr_send_cmd3(seq, payload, len);
        break;
    case 0x04u:
        if (!s_authed) {
            ESP_LOGW(TAG, "cmd4 before cmd3");
            return;
        }
        apr_send_cmd4(seq, payload, len);
        break;
    case 0x05u:
        if (!s_authed) {
            ESP_LOGW(TAG, "cmd5 before cmd3");
            return;
        }
        apr_send_cmd5(seq, payload, len);
        break;
    case 0x06u:
        ESP_LOGI(TAG, "cmd6 from hub (ignore)");
        break;
    default:
        ESP_LOGW(TAG, "cmd 0x%02x not handled", cmd);
        break;
    }
}

/* A6 -> A5 重组（与 Hub 端 proto_a6_rx_feed 相同的顺序拼接） */
static void apr_a6_feed(const uint8_t *data, uint16_t len)
{
    uint8_t frag_sn;
    uint16_t data_len;
    uint8_t a5[FOB_A5_MAX];
    uint16_t a5_len = 0u;
    bool ready = false;
    bool err = false;

    if ((data == NULL) || (len < 4u) || (data[0] != 0xA6u)) {
        return;
    }
    if (crc8(data, (uint16_t)(len - 1u)) != data[len - 1u]) {
        ESP_LOGW(TAG, "bad A6 crc");
        return;
    }

    frag_sn = data[1];
    data_len = (uint16_t)(len - 3u);

    taskENTER_CRITICAL(&s_rx_lock);
    if ((frag_sn & 0x7Fu) == 0u) {
        s_rx_len = 0u;
        s_rx_active = true;
    } else if (!s_rx_active) {
        err = true;
    }
    if (!err) {
        if ((uint32_t)s_rx_len + data_len > sizeof(s_rx_buf)) {
            err = true;
            s_rx_active = false;
            s_rx_len = 0u;
        } else {
            memcpy(&s_rx_buf[s_rx_len], &data[2], data_len);
            s_rx_len = (uint16_t)(s_rx_len + data_len);
            s_rx_last_ms = now_ms();
            if ((frag_sn & 0x80u) != 0u) {
                if (s_rx_len <= sizeof(a5)) {
                    memcpy(a5, s_rx_buf, s_rx_len);
                    a5_len = s_rx_len;
                    ready = true;
                }
                s_rx_len = 0u;
                s_rx_active = false;
            }
        }
    }
    taskEXIT_CRITICAL(&s_rx_lock);

    if (err) {
        ESP_LOGW(TAG, "A6 reassembly error");
        return;
    }
    if (ready) {
        apr_a5_handle(a5, a5_len);
    }
}

/* ---------------- 上报 ---------------- */

static uint8_t next_report_seq(void)
{
    uint8_t seq = s_report_seq++;

    if (s_report_seq < 0x80u) {
        s_report_seq = 0x80u;
    }
    return seq;
}

static void report_batt_link(void)
{
    static uint8_t last_batt = 0xFFu;
    static uint8_t last_link = 0xFFu;
    uint8_t tlv[8];
    uint8_t batt = s_batt;
    uint8_t link = s_link;
    uint16_t n = 0u;

    n = (uint16_t)(n + dp_put(&tlv[n], DPID_BATT, &batt, 1u));
    n = (uint16_t)(n + dp_put(&tlv[n], DPID_LINK, &link, 1u));
    (void)apr_send(next_report_seq(), 0x86u, tlv, (uint8_t)n);

    /* 周期上报照常发；日志只在状态变化时打印 */
    if ((batt != last_batt) || (link != last_link)) {
        last_batt = batt;
        last_link = link;
        ESP_LOGW(TAG, "state batt=%u link=%u", batt, link);
    }
}

static void report_btn(uint8_t key)
{
    uint8_t tlv[4];
    uint16_t n;
    uint8_t v = key;

    n = dp_put(tlv, DPID_BTN, &v, 1u);
    (void)apr_send(next_report_seq(), 0x86u, tlv, (uint8_t)n);
}

static void led_for_key(uint8_t key)
{
    switch (key) {
    case 1u:
        board_led_indicate(FOB_IND_ARM_OK, 0u);
        break;
    case 2u:
        board_led_indicate(FOB_IND_DISARM_OK, 0u);
        break;
    case 3u:
        board_led_indicate(FOB_IND_PANIC_SENT, 0u);
        break;
    case 4u:
        board_led_indicate(FOB_IND_CLEAR_OK, 0u);
        break;
    case 5u:
        board_led_indicate(FOB_IND_PAIR_OK, 0u);
        break;
    default:
        break;
    }
}

/* ---------------- 命令行接口 ---------------- */

void ble_fob_set_batt(uint8_t level)
{
    if (level > 2u) {
        return;
    }
    s_batt = level;
    if (s_connected && s_authed && s_subscribed) {
        report_batt_link();
        s_last_report_ms = now_ms();
    }
}

void ble_fob_set_link(uint8_t state)
{
    s_link = (state != 0u) ? 1u : 0u;
    if (s_connected && s_authed && s_subscribed) {
        report_batt_link();
        s_last_report_ms = now_ms();
    }
}

void ble_fob_sim_btn(uint8_t key)
{
    if ((key < 1u) || (key > 5u)) {
        return;
    }
    s_btn = key;
    led_for_key(key);

    if (s_connected && s_authed && s_subscribed) {
        report_btn(key);
        s_last_report_ms = now_ms();
        s_btn = 0u;
    } else {
        ESP_LOGW(TAG, "btn %u kept: link not ready", key);
    }
}

void ble_fob_get_state(fob_state_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->batt_level = s_batt;
    out->link_state = s_link;
    out->btn_event = s_btn;
    out->arm_state = s_arm;
    memcpy(out->fw, s_fw, 3u);
    out->connected = s_connected;
    out->authed = s_authed;
    out->subscribed = s_subscribed;
    memcpy(out->name, s_name, sizeof(s_name));
}

/* ---------------- GAP / 初始化 ---------------- */

static int fob_gap_event(struct ble_gap_event *event, void *arg);

static void start_adv(void)
{
    struct ble_gap_adv_params params;
    int rc;

    if (!s_synced || s_connected || ble_gap_adv_active()) {
        return;
    }

    rc = ble_gap_adv_set_data(s_adv, (int)sizeof(s_adv));
    if (rc != 0) {
        ESP_LOGE(TAG, "adv data rc=%d", rc);
        return;
    }
    rc = ble_gap_adv_rsp_set_data(s_rsp, (int)sizeof(s_rsp));
    if (rc != 0) {
        ESP_LOGW(TAG, "rsp data rc=%d", rc);
    }

    memset(&params, 0, sizeof(params));
    params.conn_mode = BLE_GAP_CONN_MODE_UND;
    params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    params.itvl_min = BLE_GAP_ADV_FAST_INTERVAL1_MIN;
    params.itvl_max = BLE_GAP_ADV_FAST_INTERVAL1_MAX;

    rc = ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER, &params,
                           fob_gap_event, NULL);
    if ((rc != 0) && (rc != BLE_HS_EALREADY)) {
        ESP_LOGE(TAG, "adv start rc=%d", rc);
        return;
    }
    ESP_LOGI(TAG, "advertising %s", s_name);
    esp_rom_printf("FOB_ADV_START\r\n");
}

static void rx_reset(void)
{
    taskENTER_CRITICAL(&s_rx_lock);
    s_rx_len = 0u;
    s_rx_active = false;
    s_rx_last_ms = 0u;
    taskEXIT_CRITICAL(&s_rx_lock);
}

static int fob_gap_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;

    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0) {
            s_conn_handle = event->connect.conn_handle;
            s_connected = true;
            s_subscribed = false;
            s_authed = false;
            s_cmd0_seen = false;
            s_link = 1u;
            s_connect_ms = now_ms();
            s_last_report_ms = s_connect_ms;
            rx_reset();
            ESP_LOGI(TAG, "connected, conn=%d, mtu=%u", s_conn_handle,
                     ble_att_mtu(s_conn_handle));
            esp_rom_printf("FOB_CONNECT\r\n");
        } else {
            ESP_LOGW(TAG, "connect failed, status=%d",
                     event->connect.status);
            start_adv();
        }
        return 0;

    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGI(TAG, "disconnected, reason=%d",
                 event->disconnect.reason);
        esp_rom_printf("FOB_DISCONNECT\r\n");
        s_connected = false;
        s_subscribed = false;
        s_authed = false;
        s_cmd0_seen = false;
        s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
        s_link = 0u;
        rx_reset();
        start_adv();
        return 0;

    case BLE_GAP_EVENT_SUBSCRIBE:
        if (event->subscribe.attr_handle == s_notify_val_handle) {
            s_subscribed = (event->subscribe.cur_notify != 0u);
            ESP_LOGI(TAG, "notify subscribe=%d", s_subscribed);
            if (s_subscribed && s_authed) {
                report_batt_link();
                s_last_report_ms = now_ms();
            }
        }
        return 0;

    case BLE_GAP_EVENT_MTU:
        ESP_LOGI(TAG, "mtu=%d", event->mtu.value);
        return 0;

    case BLE_GAP_EVENT_ADV_COMPLETE:
        ESP_LOGI(TAG, "adv complete reason=%d",
                 event->adv_complete.reason);
        if (!s_connected) {
            start_adv();
        }
        return 0;

    default:
        return 0;
    }
}

static void fob_on_reset(int reason)
{
    ESP_LOGW(TAG, "nimble reset, reason=%d", reason);
    s_synced = false;
    s_connected = false;
    s_subscribed = false;
    s_authed = false;
    s_cmd0_seen = false;
    s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
    s_link = 0u;
}

static void fob_on_sync(void)
{
    int rc;

    rc = ble_hs_util_ensure_addr(0);
    if (rc != 0) {
        ESP_LOGE(TAG, "ensure_addr rc=%d", rc);
        return;
    }
    rc = ble_hs_id_infer_auto(0, &s_own_addr_type);
    if (rc != 0) {
        ESP_LOGE(TAG, "infer addr rc=%d", rc);
        return;
    }
    s_synced = true;
    ESP_LOGI(TAG, "ble synced, addr_type=%d", s_own_addr_type);
    esp_rom_printf("FOB_BLE_SYNC\r\n");
    start_adv();
}

static void fob_host_task(void *param)
{
    (void)param;
    ESP_LOGI(TAG, "host task started");
    nimble_port_run();
    nimble_port_freertos_deinit();
}

esp_err_t ble_fob_init(void)
{
    esp_err_t err;
    int rc;

    build_adv_data();

    err = nimble_port_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nimble_port_init: %s", esp_err_to_name(err));
        return err;
    }

    ble_hs_cfg.reset_cb = fob_on_reset;
    ble_hs_cfg.sync_cb = fob_on_sync;

#if CONFIG_BT_NIMBLE_GAP_SERVICE
    ble_svc_gap_init();
#endif
    ble_svc_gatt_init();

    rc = ble_gatts_count_cfg(s_svcs);
    if (rc != 0) {
        ESP_LOGE(TAG, "gatts_count_cfg rc=%d", rc);
        return ESP_FAIL;
    }
    rc = ble_gatts_add_svcs(s_svcs);
    if (rc != 0) {
        ESP_LOGE(TAG, "gatts_add_svcs rc=%d", rc);
        return ESP_FAIL;
    }
#if CONFIG_BT_NIMBLE_GAP_SERVICE
    rc = ble_svc_gap_device_name_set(s_name);
    if (rc != 0) {
        ESP_LOGW(TAG, "gap name rc=%d", rc);
    }
#endif

    nimble_port_freertos_init(fob_host_task);
    return ESP_OK;
}

void ble_fob_tick(void)
{
    uint32_t now = now_ms();

    if (s_connected && !s_cmd0_seen &&
        ((uint32_t)(now - s_connect_ms) > FOB_CMD0_TIMEOUT_MS)) {
        ESP_LOGW(TAG, "no cmd0 in 20s, disconnect");
        (void)ble_gap_terminate(s_conn_handle,
                                BLE_ERR_REM_USER_CONN_TERM);
        return;
    }

    if (s_connected && s_authed && s_subscribed &&
        ((uint32_t)(now - s_last_report_ms) >= FOB_REPORT_PERIOD_MS)) {
        report_batt_link();
        s_last_report_ms = now;
    }

    taskENTER_CRITICAL(&s_rx_lock);
    if (s_rx_active &&
        ((uint32_t)(now - s_rx_last_ms) > FOB_A6_TIMEOUT_MS)) {
        s_rx_len = 0u;
        s_rx_active = false;
    }
    taskEXIT_CRITICAL(&s_rx_lock);
}
