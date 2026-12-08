// main/mcode_buddy_protocol.h
// Zero-allocation BLE NUS JSON protocol for Bunny Streaming Speech, Direct Voice & ask_user Cards.
#pragma once

#include "mcode_buddy_types.h"

#define MCODE_PROTO_OK             0
#define MCODE_PROTO_ERR_MALFORMED (-1)
#define MCODE_PROTO_ERR_UNKNOWN   (-2)
#define MCODE_PROTO_TX_MAX        768U

typedef struct {
    char name[MCODE_NAME_MAX];
    mcode_lang_t lang;
    bool auto_approve;
    bool ble_encrypted;
    bool battery_valid;
    uint8_t battery_pct;
    uint16_t battery_mv;
    uint32_t uptime_sec;
    uint32_t free_heap_bytes;
} mcode_device_status_t;

size_t mcode_utf8_copy_trunc(char *dst, size_t dst_size, const char *src, size_t src_len);

int mcode_protocol_parse_line(const char *json, size_t length, mcode_wire_event_t *out_event);

int mcode_protocol_format_permission(char *buf, size_t buf_size, const char *prompt_id,
                                     mcode_decision_t decision);

int mcode_protocol_format_ask_reply(char *buf, size_t buf_size,
                                    const char *ask_id, const char *step_id,
                                    const char *option_id, int option_idx);

int mcode_protocol_format_voice_begin(char *buf, size_t buf_size, uint32_t sample_rate,
                                      size_t total_adpcm_bytes, mcode_lang_t lang);

int mcode_protocol_format_voice_chunk(char *buf, size_t buf_size, uint32_t seq,
                                      const uint8_t *adpcm_slice, size_t slice_len);

int mcode_protocol_format_voice_end(char *buf, size_t buf_size, uint32_t total_chunks);

int mcode_protocol_format_ack(char *buf, size_t buf_size, const char *cmd,
                              bool ok, const char *error_msg);

int mcode_protocol_format_status(char *buf, size_t buf_size,
                                 const mcode_device_status_t *status);
