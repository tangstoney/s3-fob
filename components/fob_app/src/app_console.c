/*
 * app_console.c - Fob 模拟命令行
 *
 *   fob state
 *   fob set batt 0|1|2
 *   fob btn 1..5
 *   fob link 0|1
 */
#include "app_console.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ble_fob.h"
#include "esp_console.h"
#include "esp_err.h"
#include "esp_log.h"

static const char *TAG = "console";

static void print_state(void)
{
    fob_state_t st;

    ble_fob_get_state(&st);
    printf("name      : %s\n", st.name);
    printf("ble       : connected=%d  subscribed=%d  authed=%d\n",
           (int)st.connected, (int)st.subscribed, (int)st.authed);
    printf("batt      : %u (0 full / 1 good / 2 low)\n",
           (unsigned)st.batt_level);
    printf("link_state: %u (0 no hub / 1 connected)\n",
           (unsigned)st.link_state);
    printf("btn_event : %u\n", (unsigned)st.btn_event);
    printf("arm_state : %u (0 disarm / 1 arm)\n", (unsigned)st.arm_state);
    printf("fw        : %u.%u.%u\n", (unsigned)st.fw[0],
           (unsigned)st.fw[1], (unsigned)st.fw[2]);
}

static void print_usage(void)
{
    printf("usage:\n");
    printf("  fob state\n");
    printf("  fob set batt 0|1|2\n");
    printf("  fob btn 1..5\n");
    printf("  fob link 0|1\n");
}

static int parse_int(const char *s, int *out)
{
    char *end = NULL;
    long v;

    if ((s == NULL) || (out == NULL)) {
        return 0;
    }
    v = strtol(s, &end, 10);
    if ((end == s) || (*end != '\0')) {
        return 0;
    }
    *out = (int)v;
    return 1;
}

static int cmd_fob(int argc, char **argv)
{
    int v;

    if ((argc < 2) || (strcmp(argv[1], "state") == 0)) {
        print_state();
        return 0;
    }

    if ((strcmp(argv[1], "set") == 0) && (argc >= 4) &&
        (strcmp(argv[2], "batt") == 0)) {
        if (!parse_int(argv[3], &v) || (v < 0) || (v > 2)) {
            printf("usage: fob set batt 0|1|2\n");
            return 1;
        }
        ble_fob_set_batt((uint8_t)v);
        printf("batt_level=%d\n", v);
        return 0;
    }

    if ((strcmp(argv[1], "btn") == 0) && (argc >= 3)) {
        if (!parse_int(argv[2], &v) || (v < 1) || (v > 5)) {
            printf("usage: fob btn 1..5\n");
            return 1;
        }
        ble_fob_sim_btn((uint8_t)v);
        printf("btn_event=%d (KEY1 arm / KEY2 disarm / KEY3 alarm / "
               "KEY4 mute / KEY5 pair)\n", v);
        return 0;
    }

    if ((strcmp(argv[1], "link") == 0) && (argc >= 3)) {
        if (!parse_int(argv[2], &v) || (v < 0) || (v > 1)) {
            printf("usage: fob link 0|1\n");
            return 1;
        }
        ble_fob_set_link((uint8_t)v);
        printf("link_state=%d\n", v);
        return 0;
    }

    print_usage();
    return 1;
}

esp_err_t app_console_init(void)
{
    esp_console_repl_t *repl = NULL;
    esp_console_repl_config_t repl_cfg = ESP_CONSOLE_REPL_CONFIG_DEFAULT();
    esp_console_cmd_t cmd;
    esp_err_t err;

    repl_cfg.prompt = "fob> ";
    repl_cfg.max_cmdline_length = 128;
    repl_cfg.max_cmdline_args = 8;

    err = esp_console_register_help_command();
    if (err != ESP_OK) {
        return err;
    }

    memset(&cmd, 0, sizeof(cmd));
    cmd.command = "fob";
    cmd.help = "Fob simulation commands";
    cmd.hint = "state | set batt 0|1|2 | btn 1..5 | link 0|1";
    cmd.func = &cmd_fob;
    err = esp_console_cmd_register(&cmd);
    if (err != ESP_OK) {
        return err;
    }

    err = esp_console_new_repl_stdio(&repl_cfg, &repl);
    if (err != ESP_OK) {
        return err;
    }
    err = esp_console_start_repl(repl);
    if (err != ESP_OK) {
        return err;
    }

    ESP_LOGI(TAG, "console ready: try 'fob state', 'fob btn 1'");
    return ESP_OK;
}
