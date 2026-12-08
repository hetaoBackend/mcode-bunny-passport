// main/mcode_buddy_sfx.c
#include "mcode_buddy_sfx.h"
#include "bsp_audio.h"
#include "mcode_buddy_adpcm.h"
#include "mcode_buddy_ble.h"
#include "mcode_buddy_protocol.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <stdlib.h>

static const char *TAG = "bunny_audio";

#define AUDIO_HW_RATE      16000U
#define VOICE_OUT_RATE     8000U
#define SFX_CHUNK_LEN      256U
#define REC_PCM16_SAMPLES  512U   // 32ms @ 16kHz -> 256 samples @ 8kHz -> 128 bytes ADPCM!

typedef enum {
    AUD_CMD_SFX = 0,
    AUD_CMD_REC_START,
    AUD_CMD_REC_STOP_SEND,
    AUD_CMD_REC_CANCEL,
} aud_cmd_type_t;

typedef struct {
    aud_cmd_type_t type;
    mcode_sfx_id_t sfx;
    mcode_lang_t lang;
} aud_cmd_t;

typedef struct {
    uint16_t freq_hz;
    uint16_t dur_ms;
} note_t;

static QueueHandle_t s_aud_queue;
static bool s_audio_ok;
static bool s_codec_awake;
static mcode_voice_progress_cb_t s_progress_cb;
static volatile bool s_rec_stop_flag;
static volatile bool s_rec_cancel_flag;

// Static 32,000-byte IMA-ADPCM buffer (8.0s of 8kHz speech, zero heap fragmentation)
static uint8_t s_adpcm_buf[MCODE_VOICE_MAX_ADPCM_BYTES];

static bool ensure_codec_awake(void)
{
    if (!s_audio_ok) return false;
    if (!s_codec_awake) {
        (void)bsp_audio_wake();
        if (bsp_audio_set_format(AUDIO_HW_RATE, 16, 1) != ESP_OK) {
            return false;
        }
        bsp_audio_set_volume(68);
        s_codec_awake = true;
    }
    return true;
}

static void play_sequence(const note_t *notes, size_t count, int16_t peak_amp)
{
    if (!ensure_codec_awake() || !notes || count == 0U) return;

    int16_t chunk[SFX_CHUNK_LEN];
    for (size_t idx = 0U; idx < count; ++idx) {
        const uint32_t total_samples = ((uint32_t)notes[idx].dur_ms * AUDIO_HW_RATE) / 1000U;
        const uint32_t period = notes[idx].freq_hz > 0U ? (AUDIO_HW_RATE / notes[idx].freq_hz) : 0U;
        uint32_t phase = 0U;
        uint32_t rendered = 0U;

        while (rendered < total_samples) {
            uint32_t n = total_samples - rendered;
            if (n > SFX_CHUNK_LEN) n = SFX_CHUNK_LEN;
            for (uint32_t i = 0U; i < n; ++i) {
                const uint32_t pos = rendered + i;
                if (period < 4U) { chunk[i] = 0; continue; }
                const uint32_t half = period / 2U;
                int32_t tri = (phase < half)
                                  ? (-peak_amp + (int32_t)((2LL * peak_amp * phase) / half))
                                  : (peak_amp - (int32_t)((2LL * peak_amp * (phase - half)) / half));
                if (pos < 64U) tri = (tri * (int32_t)pos) / 64;
                else if (total_samples > 192U && pos > total_samples - 192U) {
                    tri = (tri * (int32_t)(total_samples - pos)) / 192;
                }
                chunk[i] = (int16_t)tri;
                if (++phase >= period) phase = 0U;
            }
            if (bsp_audio_write(chunk, n * sizeof(int16_t)) != ESP_OK) return;
            rendered += n;
        }
    }
}

static void transmit_voice_adpcm(size_t adpcm_len, mcode_lang_t lang)
{
    // Require at least ~0.35s (1,400 bytes ADPCM) of speech so accidental short holds don't spam
    if (adpcm_len < 1400U) {
        ESP_LOGI(TAG, "语音过短 (%u B)，已忽略", (unsigned)adpcm_len);
        return;
    }

    char line[320];
    int n = mcode_protocol_format_voice_begin(line, sizeof(line), VOICE_OUT_RATE, adpcm_len, lang);
    if (n <= 0 || mcode_ble_send_line(line, (size_t)n) != ESP_OK) {
        ESP_LOGW(TAG, "BLE 发送 voice_begin 失败");
        return;
    }
    vTaskDelay(pdMS_TO_TICKS(15));

    uint32_t seq = 0U;
    size_t offset = 0U;
    while (offset < adpcm_len) {
        size_t slice = adpcm_len - offset;
        if (slice > 120U) slice = 120U; // 120B -> 160 chars base64 -> ~200B JSON line (<240B MTU)
        n = mcode_protocol_format_voice_chunk(line, sizeof(line), seq, s_adpcm_buf + offset, slice);
        if (n <= 0) break;

        // Retry up to 1.2s if BLE TX mbuf pool is temporarily congested
        esp_err_t sent = ESP_FAIL;
        for (int attempt = 0; attempt < 60; ++attempt) {
            sent = mcode_ble_send_line(line, (size_t)n);
            if (sent == ESP_OK) break;
            vTaskDelay(pdMS_TO_TICKS(20));
        }
        if (sent != ESP_OK) {
            ESP_LOGW(TAG, "BLE 发送 voice_chunk seq=%u 超时，提前收尾已传分片", (unsigned)seq);
            break;
        }
        offset += slice;
        seq++;
        vTaskDelay(pdMS_TO_TICKS(14));
    }

    n = mcode_protocol_format_voice_end(line, sizeof(line), seq);
    if (n > 0) {
        (void)mcode_ble_send_line(line, (size_t)n);
    }
    ESP_LOGI(TAG, "语音发送完成: %u 字节 (%u 分片)", (unsigned)adpcm_len, (unsigned)seq);
}

static void record_voice_session(mcode_lang_t lang)
{
    if (!ensure_codec_awake()) {
        if (s_progress_cb) s_progress_cb(0U, 0U, true);
        return;
    }

    int16_t pcm16[REC_PCM16_SAMPLES];
    int16_t pcm8[REC_PCM16_SAMPLES / 2U];
    mcode_adpcm_state_t enc;
    mcode_adpcm_init(&enc);

    size_t adpcm_written = 0U;
    uint32_t elapsed_ms = 0U;
    int32_t dc_est = 0;
    bool hit_max_limit = false;

    while (!s_rec_stop_flag && !s_rec_cancel_flag) {
        if (adpcm_written + 128U > MCODE_VOICE_MAX_ADPCM_BYTES) {
            hit_max_limit = true;
            break;
        }
        if (bsp_audio_read(pcm16, sizeof(pcm16)) != ESP_OK) {
            break;
        }

        // Remove DC offset, apply 3x clean mic gain with soft saturation, and 2:1 downsample to 8kHz
        int32_t peak = 0;
        for (size_t i = 0U; i < REC_PCM16_SAMPLES / 2U; ++i) {
            const int32_t s0 = pcm16[i * 2U];
            const int32_t s1 = pcm16[i * 2U + 1U];
            const int32_t avg = (s0 + s1) / 2;
            dc_est = (dc_est * 31 + avg) / 32;
            int32_t boosted = (avg - dc_est) * 3;
            if (boosted > 32767) boosted = 32767;
            else if (boosted < -32768) boosted = -32768;
            pcm8[i] = (int16_t)boosted;
            const int32_t absv = boosted < 0 ? -boosted : boosted;
            if (absv > peak) peak = absv;
        }

        adpcm_written += mcode_adpcm_encode(&enc, pcm8, REC_PCM16_SAMPLES / 2U,
                                            s_adpcm_buf + adpcm_written);
        elapsed_ms += 32U;

        if (s_progress_cb && ((elapsed_ms % 96U) == 0U)) {
            uint32_t pct = (uint32_t)((peak * 100) / 18000);
            if (pct > 100U) pct = 100U;
            s_progress_cb((uint8_t)pct, elapsed_ms, false);
        }
    }

    if (s_rec_cancel_flag) {
        return;
    }
    if (hit_max_limit && s_progress_cb) {
        s_progress_cb(0U, elapsed_ms, true);
    }
    transmit_voice_adpcm(adpcm_written, lang);
}

static void audio_worker_task(void *arg)
{
    (void)arg;
    static const note_t SEQ_CLICK[]   = { {1046, 20} };
    static const note_t SEQ_ALERT[]   = { {880, 65}, {0, 20}, {1175, 85}, {0, 20}, {1397, 100} };
    static const note_t SEQ_APPROVE[] = { {988, 50}, {1319, 85} };
    static const note_t SEQ_DENY[]     = { {523, 65}, {392, 100} };
    static const note_t SEQ_LEVEL_UP[] = { {784, 60}, {988, 60}, {1175, 60}, {1568, 150} };

    for (;;) {
        aud_cmd_t cmd;
        const TickType_t wait_ticks = s_codec_awake ? pdMS_TO_TICKS(1500) : portMAX_DELAY;
        if (xQueueReceive(s_aud_queue, &cmd, wait_ticks) != pdTRUE) {
            if (s_codec_awake) {
                (void)bsp_audio_sleep();
                s_codec_awake = false;
            }
            continue;
        }

        if (cmd.type == AUD_CMD_REC_START) {
            record_voice_session(cmd.lang);
            continue;
        }
        if (cmd.type != AUD_CMD_SFX) {
            continue;
        }

        switch (cmd.sfx) {
        case MCODE_SFX_CLICK:   play_sequence(SEQ_CLICK, 1U, 2500); break;
        case MCODE_SFX_ALERT:   play_sequence(SEQ_ALERT, 5U, 4600); break;
        case MCODE_SFX_APPROVE: play_sequence(SEQ_APPROVE, 2U, 4000); break;
        case MCODE_SFX_DENY:     play_sequence(SEQ_DENY, 2U, 3800); break;
        case MCODE_SFX_LEVEL_UP: play_sequence(SEQ_LEVEL_UP, 4U, 4600); break;
        case MCODE_SFX_NONE:
        default: break;
        }
    }
}

esp_err_t mcode_sfx_init(bool audio_hw_ready, mcode_voice_progress_cb_t progress_cb)
{
    s_audio_ok = audio_hw_ready;
    s_progress_cb = progress_cb;
    if (!s_audio_ok) return ESP_OK;

    (void)bsp_audio_sleep();
    s_codec_awake = false;

    s_aud_queue = xQueueCreate(8, sizeof(aud_cmd_t));
    if (!s_aud_queue) return ESP_ERR_NO_MEM;
    if (xTaskCreate(audio_worker_task, "bunny_aud", 4096, NULL, 5, NULL) != pdPASS) {
        vQueueDelete(s_aud_queue);
        s_aud_queue = NULL;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void mcode_sfx_play(mcode_sfx_id_t sfx)
{
    if (!s_audio_ok || !s_aud_queue || sfx == MCODE_SFX_NONE) return;
    const aud_cmd_t cmd = { .type = AUD_CMD_SFX, .sfx = sfx };
    (void)xQueueSend(s_aud_queue, &cmd, 0);
}

void mcode_voice_start_record(mcode_lang_t lang)
{
    if (!s_audio_ok || !s_aud_queue) return;
    s_rec_stop_flag = false;
    s_rec_cancel_flag = false;
    const aud_cmd_t cmd = { .type = AUD_CMD_REC_START, .lang = lang };
    (void)xQueueSend(s_aud_queue, &cmd, 0);
}

void mcode_voice_stop_and_send(void)
{
    s_rec_stop_flag = true;
}

void mcode_voice_cancel(void)
{
    s_rec_cancel_flag = true;
    s_rec_stop_flag = true;
}
