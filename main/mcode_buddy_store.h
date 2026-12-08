// main/mcode_buddy_store.h
#pragma once

#include "esp_err.h"
#include "mcode_buddy_types.h"

esp_err_t mcode_store_init(void);
esp_err_t mcode_store_load(mcode_settings_t *out_settings, mcode_growth_stats_t *out_stats);
esp_err_t mcode_store_save_settings(const mcode_settings_t *settings);
esp_err_t mcode_store_save_stats(const mcode_growth_stats_t *stats);
