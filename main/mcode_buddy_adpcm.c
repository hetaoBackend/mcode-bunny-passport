// main/mcode_buddy_adpcm.c
#include "mcode_buddy_adpcm.h"

static const int8_t IMA_INDEX_TABLE[16] = {
    -1, -1, -1, -1, 2, 4, 6, 8,
    -1, -1, -1, -1, 2, 4, 6, 8
};

static const int16_t IMA_STEP_TABLE[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17,
    19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
    50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
    130, 143, 157, 173, 190, 209, 230, 253, 279, 307,
    337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
    2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358,
    5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
    15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
};

void mcode_adpcm_init(mcode_adpcm_state_t *st)
{
    if (!st) return;
    st->predictor = 0;
    st->step_index = 0;
}

static uint8_t encode_nibble(mcode_adpcm_state_t *st, int16_t sample)
{
    int32_t step = IMA_STEP_TABLE[st->step_index];
    int32_t diff = (int32_t)sample - st->predictor;
    uint8_t nibble = 0U;
    if (diff < 0) {
        nibble = 8U;
        diff = -diff;
    }

    int32_t vpdiff = step >> 3;
    if (diff >= step) {
        nibble |= 4U;
        diff -= step;
        vpdiff += step;
    }
    step >>= 1;
    if (diff >= step) {
        nibble |= 2U;
        diff -= step;
        vpdiff += step;
    }
    step >>= 1;
    if (diff >= step) {
        nibble |= 1U;
        vpdiff += step;
    }

    if (nibble & 8U) st->predictor -= vpdiff;
    else st->predictor += vpdiff;

    if (st->predictor > 32767) st->predictor = 32767;
    else if (st->predictor < -32768) st->predictor = -32768;

    st->step_index += IMA_INDEX_TABLE[nibble];
    if (st->step_index < 0) st->step_index = 0;
    else if (st->step_index > 88) st->step_index = 88;

    return (uint8_t)(nibble & 0x0FU);
}

static int16_t decode_nibble(mcode_adpcm_state_t *st, uint8_t nibble)
{
    int32_t step = IMA_STEP_TABLE[st->step_index];
    int32_t vpdiff = step >> 3;
    if (nibble & 4U) vpdiff += step;
    if (nibble & 2U) vpdiff += (step >> 1);
    if (nibble & 1U) vpdiff += (step >> 2);

    if (nibble & 8U) st->predictor -= vpdiff;
    else st->predictor += vpdiff;

    if (st->predictor > 32767) st->predictor = 32767;
    else if (st->predictor < -32768) st->predictor = -32768;

    st->step_index += IMA_INDEX_TABLE[nibble & 0x0FU];
    if (st->step_index < 0) st->step_index = 0;
    else if (st->step_index > 88) st->step_index = 88;

    return (int16_t)st->predictor;
}

size_t mcode_adpcm_encode(mcode_adpcm_state_t *st, const int16_t *pcm,
                          size_t sample_count, uint8_t *out_adpcm)
{
    if (!st || !pcm || !out_adpcm) return 0U;
    const size_t pairs = sample_count / 2U;
    for (size_t i = 0U; i < pairs; ++i) {
        const uint8_t lo = encode_nibble(st, pcm[i * 2U]);
        const uint8_t hi = encode_nibble(st, pcm[i * 2U + 1U]);
        out_adpcm[i] = (uint8_t)(lo | (uint8_t)(hi << 4U));
    }
    return pairs;
}

size_t mcode_adpcm_decode(mcode_adpcm_state_t *st, const uint8_t *adpcm,
                          size_t adpcm_bytes, int16_t *out_pcm)
{
    if (!st || !adpcm || !out_pcm) return 0U;
    for (size_t i = 0U; i < adpcm_bytes; ++i) {
        out_pcm[i * 2U]      = decode_nibble(st, (uint8_t)(adpcm[i] & 0x0FU));
        out_pcm[i * 2U + 1U] = decode_nibble(st, (uint8_t)((adpcm[i] >> 4U) & 0x0FU));
    }
    return adpcm_bytes * 2U;
}

size_t mcode_base64_encode(const uint8_t *src, size_t src_len, char *dst, size_t dst_cap)
{
    static const char B64[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    if (!dst || dst_cap == 0U) return 0U;
    dst[0] = '\0';
    if (!src || src_len == 0U) return 0U;

    const size_t needed = ((src_len + 2U) / 3U) * 4U;
    if (needed + 1U > dst_cap) return 0U;

    size_t j = 0U;
    for (size_t i = 0U; i < src_len; i += 3U) {
        const uint32_t b0 = src[i];
        const uint32_t b1 = (i + 1U < src_len) ? src[i + 1U] : 0U;
        const uint32_t b2 = (i + 2U < src_len) ? src[i + 2U] : 0U;
        const uint32_t triple = (b0 << 16U) | (b1 << 8U) | b2;

        dst[j++] = B64[(triple >> 18U) & 0x3FU];
        dst[j++] = B64[(triple >> 12U) & 0x3FU];
        dst[j++] = (i + 1U < src_len) ? B64[(triple >> 6U) & 0x3FU] : '=';
        dst[j++] = (i + 2U < src_len) ? B64[triple & 0x3FU] : '=';
    }
    dst[j] = '\0';
    return j;
}
