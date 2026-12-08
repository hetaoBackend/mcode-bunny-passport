// main/mcode_buddy_sfx.h
// Unified ES8311 worker task: plays short chimes AND captures 16kHz->8kHz IMA-ADPCM
// Hold-to-Talk voice messages, streaming them over BLE NUS without blocking UI/buttons.
#pragma once

#include "esp_err.h"
#include "mcode_buddy_types.h"

typedef void (*mcode_voice_progress_cb_t)(uint8_t level_pct, uint32_t elapsed_ms, bool auto_finished);

esp_err_t mcode_sfx_init(bool audio_hw_ready, mcode_voice_progress_cb_t progress_cb);
void mcode_sfx_play(mcode_sfx_id_t sfx);
void mcode_voice_start_record(mcode_lang_t lang);
void mcode_voice_stop_and_send(void);
void mcode_voice_cancel(void);
