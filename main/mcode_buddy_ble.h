// main/mcode_buddy_ble.h
// NimBLE Nordic UART Service (NUS) peripheral for MiniMax Code Desktop Buddy.
// Advertises MCode-XXXXXX, supports 6-digit Passkey LE Secure
// Connections bonding as well as zero-popup Open NUS mode for local macOS bridge.
#pragma once

#include "esp_err.h"
#include "mcode_buddy_types.h"

typedef enum {
    MCODE_BLE_EVT_CONNECTED = 0,
    MCODE_BLE_EVT_DISCONNECTED,
    MCODE_BLE_EVT_ENCRYPTION,
    MCODE_BLE_EVT_PASSKEY,
    MCODE_BLE_EVT_RX_LINE,
} mcode_ble_evt_type_t;

typedef struct {
    mcode_ble_evt_type_t type;
    uint32_t passkey;
    bool encrypted;
    const char *line;
    size_t line_len;
} mcode_ble_evt_t;

typedef void (*mcode_ble_cb_t)(const mcode_ble_evt_t *evt, void *user_ctx);

esp_err_t mcode_ble_init(mcode_ble_prefix_t prefix, bool require_encryption,
                         mcode_ble_cb_t cb, void *user_ctx);
const char *mcode_ble_adv_name(void);
esp_err_t mcode_ble_set_enabled(bool enabled);
esp_err_t mcode_ble_set_security_required(bool require_encryption);
esp_err_t mcode_ble_set_prefix(mcode_ble_prefix_t prefix);
esp_err_t mcode_ble_send_line(const char *data, size_t len);
esp_err_t mcode_ble_clear_bonds(void);
bool mcode_ble_is_encrypted(void);
