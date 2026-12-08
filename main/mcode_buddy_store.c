// main/mcode_buddy_store.c
#include "mcode_buddy_store.h"
#include "mcode_buddy_state.h"
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "bunny_store";
#define MCODE_NVS_NS          "bunny_bdy"
#define MCODE_KEY_SETTINGS_V4 "cfg_v4"
#define MCODE_KEY_STATS_V4    "stat_v4"

static bool s_nvs_ready;

esp_err_t mcode_store_init(void)
{
    if (s_nvs_ready) return ESP_OK;
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        err = nvs_flash_erase();
        if (err == ESP_OK) err = nvs_flash_init();
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "NVS 初始化失败: %s", esp_err_to_name(err));
        return err;
    }
    s_nvs_ready = true;
    return ESP_OK;
}

esp_err_t mcode_store_load(mcode_settings_t *out_settings, mcode_growth_stats_t *out_stats)
{
    if (!out_settings || !out_stats) return ESP_ERR_INVALID_ARG;
    mcode_settings_defaults(out_settings);
    mcode_stats_defaults(out_stats);
    if (!s_nvs_ready) return ESP_ERR_INVALID_STATE;

    nvs_handle_t h = 0;
    esp_err_t err = nvs_open(MCODE_NVS_NS, NVS_READONLY, &h);
    if (err == ESP_ERR_NVS_NOT_FOUND) return ESP_OK;
    if (err != ESP_OK) return err;

    mcode_settings_t cfg;
    size_t cfg_len = sizeof(cfg);
    if (nvs_get_blob(h, MCODE_KEY_SETTINGS_V4, &cfg, &cfg_len) == ESP_OK && cfg_len == sizeof(cfg)) {
        cfg.device_label[MCODE_NAME_MAX - 1U] = '\0';
        *out_settings = cfg;
    }

    mcode_growth_stats_t st;
    size_t st_len = sizeof(st);
    if (nvs_get_blob(h, MCODE_KEY_STATS_V4, &st, &st_len) == ESP_OK && st_len == sizeof(st)) {
        st.level = 1U + (st.total_xp / MCODE_XP_PER_LEVEL);
        *out_stats = st;
    }
    nvs_close(h);
    return ESP_OK;
}

esp_err_t mcode_store_save_settings(const mcode_settings_t *settings)
{
    if (!settings || !s_nvs_ready) return ESP_ERR_INVALID_STATE;
    nvs_handle_t h = 0;
    esp_err_t err = nvs_open(MCODE_NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_blob(h, MCODE_KEY_SETTINGS_V4, settings, sizeof(*settings));
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

esp_err_t mcode_store_save_stats(const mcode_growth_stats_t *stats)
{
    if (!stats || !s_nvs_ready) return ESP_ERR_INVALID_STATE;
    nvs_handle_t h = 0;
    esp_err_t err = nvs_open(MCODE_NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_blob(h, MCODE_KEY_STATS_V4, stats, sizeof(*stats));
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}
