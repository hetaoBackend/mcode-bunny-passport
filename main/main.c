// main/main.c —— MiniMax Bunny Chat-Bubble + Hold-to-Talk Voice Companion.
#include "bsp_audio.h"
#include "bsp_battery.h"
#include "bsp_button.h"
#include "bsp_display.h"
#include "bsp_i2c.h"
#include "bsp_pins.h"
#include "key_guard.h"

#include "mcode_buddy_ble.h"
#include "mcode_buddy_line.h"
#include "mcode_buddy_protocol.h"
#include "mcode_buddy_sfx.h"
#include "mcode_buddy_state.h"
#include "mcode_buddy_store.h"
#include "mcode_buddy_ui.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include <string.h>

static const char *TAG = "bunny_buddy";

#define KEY_GUARD_MAX_US (10LL * 1000 * 1000)
#define APP_QUEUE_DEPTH  20U
#define RX_LINE_SLOTS    2U

typedef struct {
    size_t len;
    char line[MCODE_LINE_BUFFER_MAX];
} rx_line_item_t;

typedef enum {
    APP_MSG_KEY = 0,
    APP_MSG_BLE_CONNECTED,
    APP_MSG_BLE_DISCONNECTED,
    APP_MSG_BLE_ENCRYPTION,
    APP_MSG_BLE_PASSKEY,
    APP_MSG_BLE_RX_LINE,
    APP_MSG_VOICE_PROGRESS,
    APP_MSG_TICK,
} app_msg_type_t;

typedef struct {
    app_msg_type_t type;
    mcode_key_input_t key;
    uint32_t passkey;
    uint32_t elapsed_ms;
    uint8_t level_pct;
    bool encrypted;
    bool auto_finished;
} app_msg_t;

static key_guard_t s_key_guard;
static volatile bool s_input_ready;
static QueueHandle_t s_app_queue;
static QueueHandle_t s_rx_line_queue;
static SemaphoreHandle_t s_state_mutex;
static mcode_app_state_t s_state;
static bool s_battery_hw_ok;
static uint32_t s_anim_frame;

static uint64_t now_ms(void)
{
    return (uint64_t)(esp_timer_get_time() / 1000LL);
}

static void on_voice_progress(uint8_t level_pct, uint32_t elapsed_ms, bool auto_finished)
{
    if (!s_app_queue) return;
    const app_msg_t msg = {
        .type = APP_MSG_VOICE_PROGRESS,
        .level_pct = level_pct,
        .elapsed_ms = elapsed_ms,
        .auto_finished = auto_finished,
    };
    (void)xQueueSend(s_app_queue, &msg, 0);
}

static void on_key(bsp_btn_t btn, bsp_btn_ev_t ev, void *user)
{
    (void)user;
    const bool was_armed = s_key_guard.armed;
    if (key_guard_consume(&s_key_guard, ev == BSP_BTN_RELEASE, esp_timer_get_time())) {
        if (was_armed && !s_key_guard.armed) {
            ESP_LOGI(TAG, "唤醒键已松手，恢复按键输入");
        }
        return;
    }
    if (!s_input_ready || !s_app_queue) return;

    app_msg_t msg = { .type = APP_MSG_KEY };
    if (ev == BSP_BTN_LONG && btn == BSP_BTN_OK) {
        msg.key = MCODE_KEY_OK_LONG;
    } else if (ev == BSP_BTN_RELEASE && btn == BSP_BTN_OK) {
        msg.key = MCODE_KEY_OK_RELEASE;
    } else if (ev == BSP_BTN_LONG && (btn == BSP_BTN_UP || btn == BSP_BTN_DOWN)) {
        msg.key = MCODE_KEY_MENU_LONG;
    } else if (ev == BSP_BTN_CLICK) {
        if (btn == BSP_BTN_UP) msg.key = MCODE_KEY_UP_CLICK;
        else if (btn == BSP_BTN_DOWN) msg.key = MCODE_KEY_DOWN_CLICK;
        else if (btn == BSP_BTN_OK) msg.key = MCODE_KEY_OK_CLICK;
        else return;
    } else {
        return;
    }
    (void)xQueueSend(s_app_queue, &msg, 0);
}

static void apply_effects(const mcode_state_effects_t *fx)
{
    if (!fx) return;

    if (fx->start_voice_record) {
        mcode_voice_start_record(s_state.settings.lang);
    }
    if (fx->stop_and_send_voice) {
        mcode_voice_stop_and_send();
    }
    if (fx->cancel_voice_record) {
        mcode_voice_cancel();
    }
    if (fx->sfx != MCODE_SFX_NONE) {
        mcode_sfx_play(fx->sfx);
    }
    if (fx->update_backlight) {
        bsp_display_backlight(fx->target_backlight_pct);
    }
    if (fx->persist_settings) {
        (void)mcode_store_save_settings(&s_state.settings);
    }
    if (fx->persist_stats) {
        (void)mcode_store_save_stats(&s_state.stats);
    }
    if (fx->send_permission) {
        char tx_buf[MCODE_PROTO_TX_MAX];
        const int n = mcode_protocol_format_permission(
            tx_buf, sizeof(tx_buf), fx->permission_id, fx->permission_decision);
        if (n > 0) {
            (void)mcode_ble_send_line(tx_buf, (size_t)n);
        }
    }
    if (fx->send_ask_reply) {
        char tx_buf[MCODE_PROTO_TX_MAX];
        const int n = mcode_protocol_format_ask_reply(
            tx_buf, sizeof(tx_buf),
            fx->ask_id, fx->ask_step_id, fx->ask_option_id, fx->ask_option_idx);
        if (n > 0) {
            (void)mcode_ble_send_line(tx_buf, (size_t)n);
        }
    }
    if (fx->send_status) {
        char tx_buf[MCODE_PROTO_TX_MAX];
        mcode_device_status_t rep = {0};
        xSemaphoreTake(s_state_mutex, portMAX_DELAY);
        mcode_utf8_copy_trunc(rep.name, sizeof(rep.name),
                              s_state.settings.device_label,
                              strlen(s_state.settings.device_label));
        rep.lang = s_state.settings.lang;
        rep.auto_approve = s_state.settings.auto_approve;
        rep.ble_encrypted = mcode_ble_is_encrypted();
        rep.battery_valid = (s_state.battery_soc >= 0 && s_state.battery_mv > 0);
        if (rep.battery_valid) {
            rep.battery_pct = (uint8_t)s_state.battery_soc;
            rep.battery_mv  = (uint16_t)s_state.battery_mv;
        }
        rep.uptime_sec = s_state.uptime_sec;
        rep.free_heap_bytes = s_state.free_heap_bytes;
        xSemaphoreGive(s_state_mutex);
        const int n = mcode_protocol_format_status(tx_buf, sizeof(tx_buf), &rep);
        if (n > 0) {
            (void)mcode_ble_send_line(tx_buf, (size_t)n);
        }
    }
}

static void handle_ble_rx_line(const char *line, size_t len)
{
    static mcode_wire_event_t wire_ev;
    static char tx_buf[MCODE_PROTO_TX_MAX];
    if (mcode_protocol_parse_line(line, len, &wire_ev) != MCODE_PROTO_OK) {
        return;
    }

    const uint64_t ts = now_ms();
    mcode_state_effects_t fx = {0};
    int tx_len = 0;

    xSemaphoreTake(s_state_mutex, portMAX_DELAY);
    mcode_state_on_wire_event(&s_state, &wire_ev, ts, &fx);

    if (wire_ev.type == MCODE_EVT_CMD_STATUS) {
        mcode_device_status_t rep = {0};
        mcode_utf8_copy_trunc(rep.name, sizeof(rep.name),
                              s_state.settings.device_label,
                              strlen(s_state.settings.device_label));
        rep.lang = s_state.settings.lang;
        rep.auto_approve = s_state.settings.auto_approve;
        rep.ble_encrypted = mcode_ble_is_encrypted();
        rep.battery_valid = (s_state.battery_soc >= 0 && s_state.battery_mv > 0);
        if (rep.battery_valid) {
            rep.battery_pct = (uint8_t)s_state.battery_soc;
            rep.battery_mv  = (uint16_t)s_state.battery_mv;
        }
        rep.uptime_sec = s_state.uptime_sec;
        rep.free_heap_bytes = s_state.free_heap_bytes;
        tx_len = mcode_protocol_format_status(tx_buf, sizeof(tx_buf), &rep);
    } else if (wire_ev.type == MCODE_EVT_CMD_UNPAIR) {
        tx_len = mcode_protocol_format_ack(tx_buf, sizeof(tx_buf), wire_ev.cmd_name, true, NULL);
    } else if (wire_ev.type == MCODE_EVT_CMD_UNSUPPORTED) {
        tx_len = mcode_protocol_format_ack(tx_buf, sizeof(tx_buf), wire_ev.cmd_name,
                                           false, "unsupported");
    }
    xSemaphoreGive(s_state_mutex);

    if (tx_len > 0) {
        (void)mcode_ble_send_line(tx_buf, (size_t)tx_len);
    }
    if (wire_ev.type == MCODE_EVT_CMD_UNPAIR) {
        (void)mcode_ble_clear_bonds();
    }
    apply_effects(&fx);

    if (fx.ui_dirty && bsp_lvgl_lock(200)) {
        xSemaphoreTake(s_state_mutex, portMAX_DELAY);
        mcode_ui_render(&s_state, s_anim_frame, ts);
        xSemaphoreGive(s_state_mutex);
        bsp_lvgl_unlock();
    }
}

static void on_ble_event(const mcode_ble_evt_t *evt, void *user_ctx)
{
    (void)user_ctx;
    if (!evt || !s_app_queue) return;

    if (evt->type == MCODE_BLE_EVT_RX_LINE) {
        if (!s_rx_line_queue || !evt->line || evt->line_len == 0U) return;
        static rx_line_item_t s_stage_item;
        static portMUX_TYPE s_stage_mux = portMUX_INITIALIZER_UNLOCKED;
        portENTER_CRITICAL(&s_stage_mux);
        const size_t copy_n = evt->line_len < (MCODE_LINE_BUFFER_MAX - 1U)
                                  ? evt->line_len
                                  : (MCODE_LINE_BUFFER_MAX - 1U);
        memcpy(s_stage_item.line, evt->line, copy_n);
        s_stage_item.line[copy_n] = '\0';
        s_stage_item.len = copy_n;
        const BaseType_t pushed = xQueueSend(s_rx_line_queue, &s_stage_item, 0);
        portEXIT_CRITICAL(&s_stage_mux);
        if (pushed == pdTRUE) {
            const app_msg_t wake_msg = { .type = APP_MSG_BLE_RX_LINE };
            (void)xQueueSend(s_app_queue, &wake_msg, 0);
        }
        return;
    }

    app_msg_t msg = {0};
    switch (evt->type) {
    case MCODE_BLE_EVT_CONNECTED:    msg.type = APP_MSG_BLE_CONNECTED; break;
    case MCODE_BLE_EVT_DISCONNECTED: msg.type = APP_MSG_BLE_DISCONNECTED; break;
    case MCODE_BLE_EVT_ENCRYPTION:   msg.type = APP_MSG_BLE_ENCRYPTION; msg.encrypted = evt->encrypted; break;
    case MCODE_BLE_EVT_PASSKEY:      msg.type = APP_MSG_BLE_PASSKEY; msg.passkey = evt->passkey; break;
    default: return;
    }
    (void)xQueueSend(s_app_queue, &msg, 0);
}

static void refresh_hardware_telemetry(void)
{
    int soc = s_battery_hw_ok ? bsp_battery_soc() : -1;
    int mv  = s_battery_hw_ok ? bsp_battery_mv()  : -1;
    const uint32_t up = (uint32_t)(now_ms() / 1000ULL);
    const uint32_t heap = (uint32_t)esp_get_free_heap_size();

    xSemaphoreTake(s_state_mutex, portMAX_DELAY);
    s_state.battery_soc = soc;
    s_state.battery_mv = mv;
    s_state.uptime_sec = up;
    s_state.free_heap_bytes = heap;
    xSemaphoreGive(s_state_mutex);
}

static void app_worker_task(void *arg)
{
    (void)arg;
    uint32_t tick_counter = 0U;

    for (;;) {
        app_msg_t msg;
        const bool got = (xQueueReceive(s_app_queue, &msg, pdMS_TO_TICKS(300)) == pdTRUE);
        const uint64_t ts = now_ms();
        mcode_state_effects_t fx = {0};
        bool render_needed = false;

        if (!got) msg.type = APP_MSG_TICK;

        if (msg.type == APP_MSG_BLE_RX_LINE) {
            static rx_line_item_t s_work_item;
            while (s_rx_line_queue &&
                   xQueueReceive(s_rx_line_queue, &s_work_item, 0) == pdTRUE) {
                handle_ble_rx_line(s_work_item.line, s_work_item.len);
            }
            continue;
        }

        xSemaphoreTake(s_state_mutex, portMAX_DELAY);
        switch (msg.type) {
        case APP_MSG_KEY:
            mcode_state_on_key(&s_state, msg.key, ts, &fx);
            render_needed = fx.ui_dirty;
            break;
        case APP_MSG_VOICE_PROGRESS:
            if (s_state.view == MCODE_VIEW_RECORDING) {
                s_state.mic_level_pct = msg.level_pct;
                s_state.record_elapsed_ms = msg.elapsed_ms;
                if (msg.auto_finished) {
                    s_state.view = MCODE_VIEW_HOME;
                    s_state.voice_sending = true;
                }
                render_needed = true;
            }
            break;
        case APP_MSG_BLE_CONNECTED:
            mcode_state_on_ble_connected(&s_state, ts, &fx);
            render_needed = true;
            break;
        case APP_MSG_BLE_DISCONNECTED:
            mcode_state_on_ble_disconnected(&s_state, ts, &fx);
            render_needed = true;
            break;
        case APP_MSG_BLE_ENCRYPTION:
            mcode_state_on_ble_encryption(&s_state, msg.encrypted, ts, &fx);
            render_needed = true;
            break;
        case APP_MSG_BLE_PASSKEY:
            mcode_state_on_ble_passkey(&s_state, msg.passkey, ts, &fx);
            render_needed = true;
            break;
        case APP_MSG_TICK:
        default:
            mcode_state_on_tick(&s_state, ts, &fx);
            s_anim_frame++;
            if (s_state.view == MCODE_VIEW_HOME ||
                s_state.view == MCODE_VIEW_RECORDING ||
                fx.ui_dirty || (tick_counter % 4U == 0U)) {
                render_needed = true;
            }
            break;
        }
        xSemaphoreGive(s_state_mutex);

        apply_effects(&fx);

        if (msg.type == APP_MSG_TICK) {
            tick_counter++;
            if ((tick_counter % 16U) == 0U) refresh_hardware_telemetry();
        }

        if (render_needed && bsp_lvgl_lock(150)) {
            xSemaphoreTake(s_state_mutex, portMAX_DELAY);
            mcode_ui_render(&s_state, s_anim_frame, ts);
            xSemaphoreGive(s_state_mutex);
            bsp_lvgl_unlock();
        }
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "MiniMax Bunny Voice & Bubble Companion 启动");

    const uint32_t wake_causes = esp_sleep_get_wakeup_causes();
    if (wake_causes & (1u << ESP_SLEEP_WAKEUP_GPIO)) {
        key_guard_arm(&s_key_guard, esp_timer_get_time(), KEY_GUARD_MAX_US);
    }

    (void)bsp_i2c_init();

    if (bsp_display_init() != ESP_OK || !bsp_lvgl_init()) {
        ESP_LOGE(TAG, "显示或 LVGL 初始化失败 (MOSI=%d SCLK=%d CS=%d DC=%d BL=%d)",
                 BSP_LCD_MOSI, BSP_LCD_SCLK, BSP_LCD_CS, BSP_LCD_DC, BSP_LCD_BL);
        return;
    }

    (void)mcode_store_init();
    mcode_settings_t loaded_cfg;
    mcode_growth_stats_t loaded_stats;
    (void)mcode_store_load(&loaded_cfg, &loaded_stats);

    s_state_mutex = xSemaphoreCreateMutex();
    s_app_queue = xQueueCreate(APP_QUEUE_DEPTH, sizeof(app_msg_t));
    s_rx_line_queue = xQueueCreate(RX_LINE_SLOTS, sizeof(rx_line_item_t));
    if (!s_state_mutex || !s_app_queue || !s_rx_line_queue) return;

    mcode_state_init(&s_state, &loaded_cfg, &loaded_stats, now_ms());
    bsp_display_backlight(s_state.settings.brightness_pct);

    const bool audio_ok = (bsp_audio_init() == ESP_OK);
    (void)mcode_sfx_init(audio_ok, on_voice_progress);

    s_battery_hw_ok = (bsp_battery_init() == ESP_OK);
    refresh_hardware_telemetry();

    if (mcode_ble_init(MCODE_BLE_PREFIX_MCODE,
                       s_state.settings.ble_require_encryption,
                       on_ble_event, NULL) == ESP_OK) {
        mcode_utf8_copy_trunc(s_state.adv_name, sizeof(s_state.adv_name),
                              mcode_ble_adv_name(), strlen(mcode_ble_adv_name()));
        (void)mcode_ble_set_enabled(true);
    }

    if (bsp_button_init(on_key, NULL) == ESP_OK && s_key_guard.armed) {
        const bool released = (bsp_button_read_mv() >= BSP_BTN_MV_RELEASED_MIN);
        key_guard_sync_released(&s_key_guard, released);
    }

    if (bsp_lvgl_lock(1000)) {
        mcode_ui_init(&s_state, now_ms());
        bsp_lvgl_unlock();
    }

    s_input_ready = true;
    (void)xTaskCreate(app_worker_task, "bunny_app", 8192, NULL, 5, NULL);
}
