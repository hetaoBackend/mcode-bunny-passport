// main/mcode_buddy_adpcm.h
// Pure C11 IMA-ADPCM 4-bit voice encoder + Base64 chunk formatter for Hold-to-Talk.
// Encodes 8 kHz 16-bit mono PCM at 4,000 bytes/sec (4:1 compression, zero heap).
#pragma once

#include <stddef.h>
#include <stdint.h>

typedef struct {
    int32_t predictor;
    int32_t step_index;
} mcode_adpcm_state_t;

void mcode_adpcm_init(mcode_adpcm_state_t *st);

// Encodes an even number of 16-bit PCM samples (2 samples -> 1 byte, low nibble first).
// Returns number of ADPCM bytes written (sample_count / 2).
size_t mcode_adpcm_encode(mcode_adpcm_state_t *st, const int16_t *pcm,
                          size_t sample_count, uint8_t *out_adpcm);

// Decodes ADPCM bytes back to 16-bit PCM samples (for host round-trip verification).
size_t mcode_adpcm_decode(mcode_adpcm_state_t *st, const uint8_t *adpcm,
                          size_t adpcm_bytes, int16_t *out_pcm);

// Base64 encodes raw bytes into NUL-terminated dst. Returns output length or 0 on overflow.
size_t mcode_base64_encode(const uint8_t *src, size_t src_len, char *dst, size_t dst_cap);
