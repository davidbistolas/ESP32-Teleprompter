#include "midi_ble.h"

#include <string.h>

#include "app_events.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"

static const char *TAG = "midi_ble";

/* Not in a public header (same as ESP-IDF's examples). */
void ble_store_config_init(void);

/* BLE MIDI service 03B80E5A-EDE8-4B33-A751-6CE34EC4C700 and its one characteristic
 * 7772E5DB-3868-4112-A1A9-F2669D106BF3 (little-endian byte order). */
static const ble_uuid128_t MIDI_SVC_UUID = BLE_UUID128_INIT(
    0x00, 0xC7, 0xC4, 0x4E, 0xE3, 0x6C, 0x51, 0xA7, 0x33, 0x4B, 0xE8, 0xED, 0x5A, 0x0E, 0xB8, 0x03);
static const ble_uuid128_t MIDI_CHR_UUID = BLE_UUID128_INIT(
    0xF3, 0x6B, 0x10, 0x9D, 0x66, 0xF2, 0xA9, 0xA1, 0x12, 0x41, 0x68, 0x38, 0xDB, 0xE5, 0x72, 0x77);

#define CONNECT_TIMEOUT_MS 10000

/* MIDI settings, copied in from the LVGL task by midi_ble_set_config(). */
static portMUX_TYPE s_cfg_lock = portMUX_INITIALIZER_UNLOCKED;
static char s_device_name[sizeof(((app_config_t *)0)->midi.device_name)];
static uint8_t s_channel;
static bool s_ignore_cc_zero;
static midi_binding_t s_actions[APP_ACTION_COUNT];

/* Connection, used only in the NimBLE host task. */
static uint8_t s_own_addr_type;
static uint16_t s_conn = BLE_HS_CONN_HANDLE_NONE;
static uint16_t s_svc_end;
static uint16_t s_chr_val;
static uint16_t s_cccd;
static bool s_security_tried;
static volatile midi_ble_state_t s_state = MIDI_BLE_OFF;

static void start_scan(void);
static int gap_event(struct ble_gap_event *event, void *arg);

static void set_state(midi_ble_state_t state)
{
    if (s_state != state) {
        s_state = state;
        app_events_post_arg(APP_EVT_MIDI_STATE, state);
    }
}

/* ---------- MIDI messages ---------- */

static void handle_message(uint8_t status, uint8_t d1, uint8_t d2)
{
    uint8_t kind = status & 0xF0;
    uint8_t channel = (status & 0x0F) + 1;
    taskENTER_CRITICAL(&s_cfg_lock);
    bool ignore_cc_zero = s_ignore_cc_zero;
    taskEXIT_CRITICAL(&s_cfg_lock);
    midi_msg_type_t type;
    switch (kind) {
    case 0xB0:
        ESP_LOGI(TAG, "ch %u CC %u value %u", channel, d1, d2);
        // Any value counts as a press: some pedals (the Pocket Control) send a fixed
        // value, even 0. For pedals that also send 0 on release, the config can skip 0.
        if (d2 == 0 && ignore_cc_zero) {
            return;
        }
        type = MIDI_MSG_CC;
        break;
    case 0xC0:
        ESP_LOGI(TAG, "ch %u Program %u", channel, d1);
        type = MIDI_MSG_PROGRAM;
        break;
    case 0x90:
        ESP_LOGI(TAG, "ch %u Note On %u velocity %u", channel, d1, d2);
        if (d2 == 0) {
            return;   // Note On with velocity 0 is a Note Off
        }
        type = MIDI_MSG_NOTE;
        break;
    default:
        return;
    }
    app_events_post_arg(APP_EVT_MIDI_MESSAGE, MIDI_MSG_PACK(type, channel, d1));   // for "learn"

    uint8_t want_channel;
    midi_binding_t actions[APP_ACTION_COUNT];
    taskENTER_CRITICAL(&s_cfg_lock);
    want_channel = s_channel;
    memcpy(actions, s_actions, sizeof(actions));
    taskEXIT_CRITICAL(&s_cfg_lock);

    if (want_channel != 0 && channel != want_channel) {
        return;
    }
    for (int a = 0; a < APP_ACTION_COUNT; a++) {
        if (actions[a].type == type && actions[a].number == d1) {
            ESP_LOGI(TAG, "-> %s", config_action_name((app_action_t)a));
            app_events_post_arg(APP_EVT_ACTION, a);
        }
    }
}

/*
 * A BLE MIDI packet: a header byte, then messages, each normally preceded by a
 * timestamp byte (both have bit 7 set). Running status is allowed, with or
 * without a timestamp before the data bytes. System exclusive is skipped.
 */
static void parse_packet(const uint8_t *p, size_t len)
{
    if (len < 2 || !(p[0] & 0x80)) {
        return;
    }
    size_t i = 1;
    uint8_t status = 0;
    while (i < len) {
        if (p[i] & 0x80) {          // timestamp
            if (++i >= len) {
                break;
            }
            if (p[i] & 0x80) {      // status byte
                uint8_t b = p[i++];
                if (b == 0xF0) {    // sysex: skip to its end
                    while (i < len && p[i] != 0xF7) {
                        i++;
                    }
                    i++;
                    status = 0;
                    continue;
                }
                if (b >= 0xF8) {    // real-time: no data, doesn't affect running status
                    continue;
                }
                status = b;
            }
        }
        if (status < 0x80 || status >= 0xF0) {
            i++;                    // data with no usable status: skip it
            continue;
        }
        uint8_t kind = status & 0xF0;
        size_t need = (kind == 0xC0 || kind == 0xD0) ? 1 : 2;
        if (i + need > len) {
            break;
        }
        handle_message(status, p[i], need == 2 ? p[i + 1] : 0);
        i += need;
    }
}

/* ---------- GATT setup: find the MIDI characteristic and subscribe ---------- */

static void fail(const char *what, int rc)
{
    ESP_LOGW(TAG, "%s failed (%d); disconnecting", what, rc);
    if (s_conn != BLE_HS_CONN_HANDLE_NONE) {
        ble_gap_terminate(s_conn, BLE_ERR_REM_USER_CONN_TERM);
    }
}

static int on_subscribed(uint16_t conn, const struct ble_gatt_error *error,
                         struct ble_gatt_attr *attr, void *arg);

static void subscribe(void)
{
    static const uint8_t enable_notify[2] = { 0x01, 0x00 };
    int rc = ble_gattc_write_flat(s_conn, s_cccd, enable_notify, sizeof(enable_notify), on_subscribed, NULL);
    if (rc != 0) {
        fail("Subscribe", rc);
    }
}

static int on_subscribed(uint16_t conn, const struct ble_gatt_error *error,
                         struct ble_gatt_attr *attr, void *arg)
{
    if (error->status == 0) {
        ESP_LOGI(TAG, "Receiving MIDI");
        set_state(MIDI_BLE_CONNECTED);
        return 0;
    }
    bool needs_pairing = error->status == BLE_HS_ATT_ERR(BLE_ATT_ERR_INSUFFICIENT_AUTHEN)
                         || error->status == BLE_HS_ATT_ERR(BLE_ATT_ERR_INSUFFICIENT_ENC);
    if (needs_pairing && !s_security_tried) {
        // Pair, then subscribe again from BLE_GAP_EVENT_ENC_CHANGE.
        ESP_LOGI(TAG, "Controller wants pairing");
        s_security_tried = true;
        int rc = ble_gap_security_initiate(conn);
        if (rc != 0) {
            fail("Pairing", rc);
        }
        return 0;
    }
    fail("Subscribe", error->status);
    return 0;
}

static int on_descriptor(uint16_t conn, const struct ble_gatt_error *error,
                         uint16_t chr_val_handle, const struct ble_gatt_dsc *dsc, void *arg)
{
    if (error->status == 0) {
        if (ble_uuid_cmp(&dsc->uuid.u, BLE_UUID16_DECLARE(BLE_GATT_DSC_CLT_CFG_UUID16)) == 0) {
            s_cccd = dsc->handle;
        }
        return 0;
    }
    if (error->status != BLE_HS_EDONE) {
        fail("Descriptor discovery", error->status);
    } else if (s_cccd == 0) {
        fail("Finding the notify descriptor", BLE_HS_ENOENT);
    } else {
        subscribe();
    }
    return 0;
}

static int on_characteristic(uint16_t conn, const struct ble_gatt_error *error,
                             const struct ble_gatt_chr *chr, void *arg)
{
    if (error->status == 0) {
        if (s_chr_val == 0) {
            s_chr_val = chr->val_handle;
        }
        return 0;
    }
    if (error->status != BLE_HS_EDONE || s_chr_val == 0) {
        fail("Finding the MIDI characteristic", error->status);
        return 0;
    }
    int rc = ble_gattc_disc_all_dscs(conn, s_chr_val, s_svc_end, on_descriptor, NULL);
    if (rc != 0) {
        fail("Descriptor discovery", rc);
    }
    return 0;
}

static int on_service(uint16_t conn, const struct ble_gatt_error *error,
                      const struct ble_gatt_svc *svc, void *arg)
{
    static uint16_t start;
    if (error->status == 0) {
        start = svc->start_handle;
        s_svc_end = svc->end_handle;
        return 0;
    }
    if (error->status != BLE_HS_EDONE || s_svc_end == 0) {
        fail("Finding the MIDI service", error->status);
        return 0;
    }
    int rc = ble_gattc_disc_chrs_by_uuid(conn, start, s_svc_end, &MIDI_CHR_UUID.u, on_characteristic, NULL);
    if (rc != 0) {
        fail("Characteristic discovery", rc);
    }
    return 0;
}

static void start_discovery(void)
{
    s_svc_end = s_chr_val = s_cccd = 0;
    int rc = ble_gattc_disc_svc_by_uuid(s_conn, &MIDI_SVC_UUID.u, on_service, NULL);
    if (rc != 0) {
        fail("Service discovery", rc);
    }
}

/* ---------- scanning and connecting ---------- */

static bool is_our_controller(const struct ble_gap_disc_desc *disc)
{
    struct ble_hs_adv_fields fields;
    if (ble_hs_adv_parse_fields(&fields, disc->data, disc->length_data) != 0) {
        return false;
    }
    char want[sizeof(s_device_name)];
    taskENTER_CRITICAL(&s_cfg_lock);
    memcpy(want, s_device_name, sizeof(want));
    taskEXIT_CRITICAL(&s_cfg_lock);

    if (want[0] != '\0') {
        return fields.name != NULL && fields.name_len == strlen(want)
               && memcmp(fields.name, want, fields.name_len) == 0;
    }
    for (int i = 0; i < fields.num_uuids128; i++) {   // no name set: any BLE MIDI device
        if (ble_uuid_cmp(&fields.uuids128[i].u, &MIDI_SVC_UUID.u) == 0) {
            return true;
        }
    }
    return false;
}

static void start_scan(void)
{
    struct ble_gap_disc_params params = {
        .filter_duplicates = 1,
        .passive = 0,          // active: the name is often only in the scan response
    };
    int rc = ble_gap_disc(s_own_addr_type, BLE_HS_FOREVER, &params, gap_event, NULL);
    if (rc != 0 && rc != BLE_HS_EALREADY) {
        ESP_LOGE(TAG, "Can't start scanning (%d)", rc);
        return;
    }
    set_state(MIDI_BLE_SEARCHING);
}

static void connect_to(const ble_addr_t *addr)
{
    int rc = ble_gap_disc_cancel();
    if (rc != 0 && rc != BLE_HS_EALREADY) {
        return;
    }
    set_state(MIDI_BLE_CONNECTING);
    rc = ble_gap_connect(s_own_addr_type, addr, CONNECT_TIMEOUT_MS, NULL, gap_event, NULL);
    if (rc != 0) {
        ESP_LOGW(TAG, "Can't connect (%d)", rc);
        start_scan();
    }
}

static int gap_event(struct ble_gap_event *event, void *arg)
{
    switch (event->type) {
    case BLE_GAP_EVENT_DISC:
        if (is_our_controller(&event->disc)) {
            ESP_LOGI(TAG, "Found the controller; connecting");
            connect_to(&event->disc.addr);
        }
        return 0;

    case BLE_GAP_EVENT_DISC_COMPLETE:
        if (s_conn == BLE_HS_CONN_HANDLE_NONE && s_state == MIDI_BLE_SEARCHING) {
            start_scan();
        }
        return 0;

    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status != 0) {
            ESP_LOGW(TAG, "Connection failed (%d)", event->connect.status);
            start_scan();
            return 0;
        }
        ESP_LOGI(TAG, "Connected");
        s_conn = event->connect.conn_handle;
        s_security_tried = false;
        start_discovery();
        return 0;

    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGI(TAG, "Disconnected (reason 0x%x)", event->disconnect.reason);
        s_conn = BLE_HS_CONN_HANDLE_NONE;
        start_scan();
        return 0;

    case BLE_GAP_EVENT_ENC_CHANGE:
        if (event->enc_change.status == 0) {
            ESP_LOGI(TAG, "Paired");
            if (s_cccd != 0) {
                subscribe();
            }
        } else {
            fail("Pairing", event->enc_change.status);
        }
        return 0;

    case BLE_GAP_EVENT_REPEAT_PAIRING: {
        // The controller forgot our old pairing: drop ours and pair again.
        struct ble_gap_conn_desc desc;
        if (ble_gap_conn_find(event->repeat_pairing.conn_handle, &desc) == 0) {
            ble_store_util_delete_peer(&desc.peer_id_addr);
        }
        return BLE_GAP_REPEAT_PAIRING_RETRY;
    }

    case BLE_GAP_EVENT_NOTIFY_RX:
        if (event->notify_rx.attr_handle == s_chr_val) {
            uint8_t buf[64];
            uint16_t len = OS_MBUF_PKTLEN(event->notify_rx.om);
            if (len > sizeof(buf)) {
                len = sizeof(buf);
            }
            if (os_mbuf_copydata(event->notify_rx.om, 0, len, buf) == 0) {
                parse_packet(buf, len);
            }
        }
        return 0;

    default:
        return 0;
    }
}

/* ---------- stack setup ---------- */

static void on_sync(void)
{
    int rc = ble_hs_util_ensure_addr(0);
    if (rc == 0) {
        rc = ble_hs_id_infer_auto(0, &s_own_addr_type);
    }
    if (rc != 0) {
        ESP_LOGE(TAG, "No Bluetooth address (%d)", rc);
        return;
    }
    start_scan();
}

static void on_reset(int reason)
{
    ESP_LOGW(TAG, "Bluetooth host reset (%d)", reason);
    s_conn = BLE_HS_CONN_HANDLE_NONE;
    set_state(MIDI_BLE_OFF);
}

static void host_task(void *param)
{
    nimble_port_run();   // returns only when nimble_port_stop() is called
    nimble_port_freertos_deinit();
}

esp_err_t midi_ble_init(void)
{
    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Bluetooth init failed: %s", esp_err_to_name(err));
        return err;
    }
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.reset_cb = on_reset;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;

    // "Just works" pairing, kept (bonded) so the controller reconnects without asking again.
    ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_NO_IO;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;

#if CONFIG_BT_NIMBLE_GAP_SERVICE   // only built with the peripheral role, which we don't use
    ble_svc_gap_device_name_set("Teleprompter");
#endif
    ble_store_config_init();
    nimble_port_freertos_init(host_task);
    return ESP_OK;
}

void midi_ble_set_config(const app_config_t *config)
{
    taskENTER_CRITICAL(&s_cfg_lock);
    bool name_changed = strcmp(s_device_name, config->midi.device_name) != 0;
    memcpy(s_device_name, config->midi.device_name, sizeof(s_device_name));
    s_channel = config->midi.channel;
    s_ignore_cc_zero = config->midi.ignore_cc_value_0;
    memcpy(s_actions, config->midi.actions, sizeof(s_actions));
    taskEXIT_CRITICAL(&s_cfg_lock);
    // Connected to a controller with another name: drop it, so the scan finds the new one.
    uint16_t conn = s_conn;
    if (name_changed && conn != BLE_HS_CONN_HANDLE_NONE) {
        ESP_LOGI(TAG, "Controller name changed; reconnecting");
        ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
    }
}

midi_ble_state_t midi_ble_get_state(void)
{
    return s_state;
}
