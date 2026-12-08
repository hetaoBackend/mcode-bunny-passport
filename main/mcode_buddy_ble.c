// main/mcode_buddy_ble.c
#include "mcode_buddy_ble.h"
#include "mcode_buddy_line.h"

#include "esp_log.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "host/ble_att.h"
#include "host/ble_gap.h"
#include "host/ble_gatt.h"
#include "host/ble_hs.h"
#include "host/ble_hs_mbuf.h"
#include "host/ble_sm.h"
#include "host/ble_store.h"
#include "host/util/util.h"
#include "nimble/ble.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "nvs.h"
#include "os/os_mbuf.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

#include <stdio.h>
#include <string.h>

static const char *TAG = "mcode_ble";

// Nordic UART Service UUIDs (little-endian byte order for NimBLE BLE_UUID128_INIT)
static const ble_uuid128_t s_nus_svc_uuid = BLE_UUID128_INIT(
    0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0,
    0x93, 0xf3, 0xa3, 0xb5, 0x01, 0x00, 0x40, 0x6e);
static const ble_uuid128_t s_nus_rx_uuid = BLE_UUID128_INIT(
    0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0,
    0x93, 0xf3, 0xa3, 0xb5, 0x02, 0x00, 0x40, 0x6e);
static const ble_uuid128_t s_nus_tx_uuid = BLE_UUID128_INIT(
    0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0,
    0x93, 0xf3, 0xa3, 0xb5, 0x03, 0x00, 0x40, 0x6e);

void ble_store_config_init(void);

static SemaphoreHandle_t s_ble_lock;
static mcode_ble_cb_t s_cb;
static void *s_cb_ctx;
static mcode_line_buffer_t s_rx_line;
static uint8_t s_mac[6];
static char s_adv_name[MCODE_NAME_MAX] = "MCode-000000";
static uint8_t s_own_addr_type;
static uint16_t s_tx_val_handle;
static uint16_t s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static bool s_initialized;
static bool s_host_started;
static bool s_synced;
static bool s_enabled;
static bool s_require_enc;
static bool s_encrypted;
static bool s_notify_enabled;

static int gap_event_cb(struct ble_gap_event *event, void *arg);
static int gatt_access_cb(uint16_t conn_handle, uint16_t attr_handle,
                          struct ble_gatt_access_ctxt *ctxt, void *arg);

static const struct ble_gatt_svc_def s_gatt_svcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &s_nus_svc_uuid.u,
        .characteristics = (struct ble_gatt_chr_def[]) {
            {
                .uuid = &s_nus_rx_uuid.u,
                .access_cb = gatt_access_cb,
                .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP,
            },
            {
                .uuid = &s_nus_tx_uuid.u,
                .access_cb = gatt_access_cb,
                .val_handle = &s_tx_val_handle,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY,
            },
            { 0 },
        },
    },
    { 0 },
};

static void format_adv_name(mcode_ble_prefix_t prefix)
{
    (void)prefix;
    (void)snprintf(s_adv_name, sizeof(s_adv_name), "MCode-%02X%02X%02X",
                   s_mac[3], s_mac[4], s_mac[5]);
}

static void emit_evt(const mcode_ble_evt_t *evt)
{
    if (s_cb) s_cb(evt, s_cb_ctx);
}

static void reconcile_advertising(void)
{
    xSemaphoreTake(s_ble_lock, portMAX_DELAY);
    const bool should_adv = s_enabled && s_synced && (s_conn_handle == BLE_HS_CONN_HANDLE_NONE);
    xSemaphoreGive(s_ble_lock);

    if (!should_adv) {
        if (ble_gap_adv_active()) {
            (void)ble_gap_adv_stop();
        }
        return;
    }

    if (ble_gap_adv_active()) {
        (void)ble_gap_adv_stop();
    }

    (void)ble_svc_gap_device_name_set(s_adv_name);

    struct ble_hs_adv_fields adv = {0};
    adv.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    adv.uuids128 = (ble_uuid128_t *)&s_nus_svc_uuid;
    adv.num_uuids128 = 1;
    adv.uuids128_is_complete = 1;
    int rc = ble_gap_adv_set_fields(&adv);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_gap_adv_set_fields 失败: %d", rc);
        return;
    }

    struct ble_hs_adv_fields rsp = {0};
    rsp.name = (const uint8_t *)s_adv_name;
    rsp.name_len = (uint8_t)strlen(s_adv_name);
    rsp.name_is_complete = 1;
    rc = ble_gap_adv_rsp_set_fields(&rsp);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_gap_adv_rsp_set_fields 失败: %d", rc);
        return;
    }

    struct ble_gap_adv_params params = {0};
    params.conn_mode = BLE_GAP_CONN_MODE_UND;
    params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    rc = ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER, &params, gap_event_cb, NULL);
    if (rc != 0 && rc != BLE_HS_EALREADY) {
        ESP_LOGE(TAG, "ble_gap_adv_start 失败: %d", rc);
    } else {
        ESP_LOGI(TAG, "BLE 广播就绪: %s", s_adv_name);
    }
}

static bool on_rx_line_ready(const char *line, size_t len, void *ctx)
{
    (void)ctx;
    // Release s_ble_lock around emit_evt so callbacks may safely query/send BLE state.
    xSemaphoreGive(s_ble_lock);
    const mcode_ble_evt_t evt = {
        .type = MCODE_BLE_EVT_RX_LINE,
        .line = line,
        .line_len = len,
    };
    emit_evt(&evt);
    xSemaphoreTake(s_ble_lock, portMAX_DELAY);
    return s_enabled && (s_conn_handle != BLE_HS_CONN_HANDLE_NONE);
}

static int gatt_access_cb(uint16_t conn_handle, uint16_t attr_handle,
                          struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)attr_handle;
    (void)arg;
    if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        return 0;
    }
    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) {
        return BLE_ATT_ERR_UNLIKELY;
    }

    xSemaphoreTake(s_ble_lock, portMAX_DELAY);
    const bool ok_conn = s_enabled && (conn_handle == s_conn_handle);
    const bool need_enc = s_require_enc && !s_encrypted;
    xSemaphoreGive(s_ble_lock);

    if (!ok_conn) return BLE_ATT_ERR_UNLIKELY;
    if (need_enc) {
        (void)ble_gap_security_initiate(conn_handle);
        return BLE_ATT_ERR_INSUFFICIENT_ENC;
    }

    for (struct os_mbuf *m = ctxt->om; m != NULL; m = SLIST_NEXT(m, om_next)) {
        xSemaphoreTake(s_ble_lock, portMAX_DELAY);
        const bool keep_going = mcode_line_push(&s_rx_line, m->om_data, m->om_len,
                                                on_rx_line_ready, NULL);
        xSemaphoreGive(s_ble_lock);
        if (!keep_going) break;
    }
    return 0;
}

static int gap_event_cb(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT: {
        if (event->connect.status != 0) {
            reconcile_advertising();
            return 0;
        }
        bool initiate_sec = false;
        xSemaphoreTake(s_ble_lock, portMAX_DELAY);
        if (!s_enabled || s_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
            xSemaphoreGive(s_ble_lock);
            (void)ble_gap_terminate(event->connect.conn_handle, BLE_ERR_CONN_LIMIT);
            return 0;
        }
        s_conn_handle = event->connect.conn_handle;
        s_encrypted = false;
        s_notify_enabled = false;
        mcode_line_init(&s_rx_line);
        initiate_sec = s_require_enc;
        xSemaphoreGive(s_ble_lock);

        const mcode_ble_evt_t evt = { .type = MCODE_BLE_EVT_CONNECTED };
        emit_evt(&evt);

        if (initiate_sec) {
            (void)ble_gap_security_initiate(event->connect.conn_handle);
        }
        return 0;
    }

    case BLE_GAP_EVENT_DISCONNECT:
        xSemaphoreTake(s_ble_lock, portMAX_DELAY);
        if (s_conn_handle == event->disconnect.conn.conn_handle) {
            s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
            s_encrypted = false;
            s_notify_enabled = false;
            mcode_line_init(&s_rx_line);
        }
        xSemaphoreGive(s_ble_lock);
        {
            const mcode_ble_evt_t evt = { .type = MCODE_BLE_EVT_DISCONNECTED };
            emit_evt(&evt);
        }
        reconcile_advertising();
        return 0;

    case BLE_GAP_EVENT_ADV_COMPLETE:
        reconcile_advertising();
        return 0;

    case BLE_GAP_EVENT_SUBSCRIBE:
        xSemaphoreTake(s_ble_lock, portMAX_DELAY);
        if (s_conn_handle == event->subscribe.conn_handle &&
            event->subscribe.attr_handle == s_tx_val_handle) {
            s_notify_enabled = (event->subscribe.cur_notify != 0);
        }
        xSemaphoreGive(s_ble_lock);
        return 0;

    case BLE_GAP_EVENT_ENC_CHANGE: {
        struct ble_gap_conn_desc desc = {0};
        bool enc = false;
        if (event->enc_change.status == 0 &&
            ble_gap_conn_find(event->enc_change.conn_handle, &desc) == 0) {
            enc = desc.sec_state.encrypted != 0;
        }
        xSemaphoreTake(s_ble_lock, portMAX_DELAY);
        if (s_conn_handle == event->enc_change.conn_handle) {
            s_encrypted = enc;
        }
        xSemaphoreGive(s_ble_lock);
        const mcode_ble_evt_t evt = {
            .type = MCODE_BLE_EVT_ENCRYPTION,
            .encrypted = enc,
        };
        emit_evt(&evt);
        return 0;
    }

    case BLE_GAP_EVENT_PASSKEY_ACTION:
        if (event->passkey.params.action == BLE_SM_IOACT_DISP) {
            const uint32_t pk = esp_random() % 1000000U;
            struct ble_sm_io io = {
                .action = BLE_SM_IOACT_DISP,
                .passkey = pk,
            };
            const mcode_ble_evt_t evt = {
                .type = MCODE_BLE_EVT_PASSKEY,
                .passkey = pk,
            };
            emit_evt(&evt);
            return ble_sm_inject_io(event->passkey.conn_handle, &io);
        }
        return BLE_HS_ENOTSUP;

    case BLE_GAP_EVENT_REPEAT_PAIRING: {
        struct ble_gap_conn_desc desc = {0};
        if (ble_gap_conn_find(event->repeat_pairing.conn_handle, &desc) == 0) {
            (void)ble_store_util_delete_peer(&desc.peer_id_addr);
            return BLE_GAP_REPEAT_PAIRING_RETRY;
        }
        return BLE_GAP_REPEAT_PAIRING_IGNORE;
    }

    default:
        return 0;
    }
}

static void on_ble_reset(int reason)
{
    ESP_LOGW(TAG, "NimBLE host reset: %d", reason);
    xSemaphoreTake(s_ble_lock, portMAX_DELAY);
    const bool had_conn = (s_conn_handle != BLE_HS_CONN_HANDLE_NONE);
    s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
    s_encrypted = false;
    s_notify_enabled = false;
    s_synced = false;
    mcode_line_init(&s_rx_line);
    xSemaphoreGive(s_ble_lock);

    if (had_conn) {
        const mcode_ble_evt_t evt = { .type = MCODE_BLE_EVT_DISCONNECTED };
        emit_evt(&evt);
    }
}

static void on_ble_sync(void)
{
    int rc = ble_hs_util_ensure_addr(0);
    if (rc == 0) rc = ble_hs_id_infer_auto(0, &s_own_addr_type);
    if (rc != 0) {
        ESP_LOGE(TAG, "BLE 地址协商失败: %d", rc);
        return;
    }
    xSemaphoreTake(s_ble_lock, portMAX_DELAY);
    s_synced = true;
    xSemaphoreGive(s_ble_lock);
    reconcile_advertising();
}

static void nimble_host_task(void *param)
{
    (void)param;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

esp_err_t mcode_ble_init(mcode_ble_prefix_t prefix, bool require_encryption,
                         mcode_ble_cb_t cb, void *user_ctx)
{
    if (s_initialized) return ESP_OK;

    s_ble_lock = xSemaphoreCreateMutex();
    if (!s_ble_lock) return ESP_ERR_NO_MEM;

    s_cb = cb;
    s_cb_ctx = user_ctx;
    s_require_enc = require_encryption;
    mcode_line_init(&s_rx_line);

    if (esp_read_mac(s_mac, ESP_MAC_BT) != ESP_OK) {
        memset(s_mac, 0, sizeof(s_mac));
    }
    format_adv_name(prefix);

    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nimble_port_init 失败: %s", esp_err_to_name(err));
        vSemaphoreDelete(s_ble_lock);
        s_ble_lock = NULL;
        return err;
    }

    ble_hs_cfg.reset_cb = on_ble_reset;
    ble_hs_cfg.sync_cb = on_ble_sync;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_DISP_ONLY;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 1;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;

    ble_svc_gap_init();
    ble_svc_gatt_init();
    int rc = ble_gatts_count_cfg(s_gatt_svcs);
    if (rc == 0) rc = ble_gatts_add_svcs(s_gatt_svcs);
    if (rc == 0) rc = ble_svc_gap_device_name_set(s_adv_name);
    if (rc != 0) {
        ESP_LOGE(TAG, "BLE GATT 注册失败: %d", rc);
        (void)nimble_port_deinit();
        vSemaphoreDelete(s_ble_lock);
        s_ble_lock = NULL;
        return ESP_FAIL;
    }

    ble_store_config_init();
    s_initialized = true;
    return ESP_OK;
}

const char *mcode_ble_adv_name(void)
{
    return s_adv_name;
}

esp_err_t mcode_ble_set_enabled(bool enabled)
{
    if (!s_initialized) return ESP_ERR_INVALID_STATE;
    uint16_t active_conn = BLE_HS_CONN_HANDLE_NONE;
    bool start_host = false;

    xSemaphoreTake(s_ble_lock, portMAX_DELAY);
    s_enabled = enabled;
    if (enabled && !s_host_started) {
        s_host_started = true;
        start_host = true;
    }
    if (!enabled) {
        active_conn = s_conn_handle;
    }
    xSemaphoreGive(s_ble_lock);

    if (start_host) {
        nimble_port_freertos_init(nimble_host_task);
        return ESP_OK;
    }
    if (!enabled && active_conn != BLE_HS_CONN_HANDLE_NONE) {
        (void)ble_gap_terminate(active_conn, BLE_ERR_REM_USER_CONN_TERM);
    }
    reconcile_advertising();
    return ESP_OK;
}

esp_err_t mcode_ble_set_security_required(bool require_encryption)
{
    if (!s_initialized) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_ble_lock, portMAX_DELAY);
    s_require_enc = require_encryption;
    const uint16_t conn = s_conn_handle;
    const bool need_sec = require_encryption && !s_encrypted && (conn != BLE_HS_CONN_HANDLE_NONE);
    xSemaphoreGive(s_ble_lock);
    if (need_sec) {
        (void)ble_gap_security_initiate(conn);
    }
    return ESP_OK;
}

esp_err_t mcode_ble_set_prefix(mcode_ble_prefix_t prefix)
{
    if (!s_initialized) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_ble_lock, portMAX_DELAY);
    format_adv_name(prefix);
    xSemaphoreGive(s_ble_lock);
    reconcile_advertising();
    return ESP_OK;
}

esp_err_t mcode_ble_send_line(const char *data, size_t len)
{
    if (!s_initialized || !data || len == 0U) return ESP_ERR_INVALID_ARG;

    xSemaphoreTake(s_ble_lock, portMAX_DELAY);
    const uint16_t conn = s_conn_handle;
    const bool ready = s_enabled && (conn != BLE_HS_CONN_HANDLE_NONE) && s_notify_enabled &&
                       (!s_require_enc || s_encrypted);
    xSemaphoreGive(s_ble_lock);

    if (!ready) return ESP_ERR_INVALID_STATE;

    const uint16_t mtu = ble_att_mtu(conn);
    size_t chunk_max = (mtu > 3U) ? (size_t)(mtu - 3U) : 20U;
    if (chunk_max > 240U) chunk_max = 240U;

    size_t offset = 0U;
    while (offset < len) {
        size_t chunk = len - offset;
        if (chunk > chunk_max) chunk = chunk_max;
        struct os_mbuf *om = ble_hs_mbuf_from_flat(data + offset, (uint16_t)chunk);
        if (!om) return ESP_ERR_NO_MEM;
        int rc = ble_gatts_notify_custom(conn, s_tx_val_handle, om);
        if (rc != 0) return ESP_FAIL;
        offset += chunk;
    }
    return ESP_OK;
}

esp_err_t mcode_ble_clear_bonds(void)
{
    if (!s_initialized) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_ble_lock, portMAX_DELAY);
    const uint16_t conn = s_conn_handle;
    xSemaphoreGive(s_ble_lock);

    if (conn != BLE_HS_CONN_HANDLE_NONE) {
        (void)ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
    }

    nvs_handle_t h = 0;
    if (nvs_open("nimble_bond", NVS_READWRITE, &h) == ESP_OK) {
        (void)nvs_erase_all(h);
        (void)nvs_commit(h);
        nvs_close(h);
    }
    ble_store_config_init();
    reconcile_advertising();
    return ESP_OK;
}

bool mcode_ble_is_encrypted(void)
{
    if (!s_initialized) return false;
    xSemaphoreTake(s_ble_lock, portMAX_DELAY);
    const bool enc = s_encrypted;
    xSemaphoreGive(s_ble_lock);
    return enc;
}
