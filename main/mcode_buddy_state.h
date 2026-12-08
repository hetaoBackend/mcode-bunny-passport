// main/mcode_buddy_state.h
// Cyber-Deck Companion Stage + Level/XP + Streaming Speech + Hold-to-Talk + ask_user state machine.
#pragma once

#include "mcode_buddy_types.h"

typedef struct {
    mcode_sfx_id_t sfx;
    bool persist_settings;
    bool persist_stats;
    bool send_permission;
    mcode_decision_t permission_decision;
    char permission_id[MCODE_PROMPT_ID_MAX];
    bool send_ask_reply;
    char ask_id[MCODE_ASK_ID_MAX];
    char ask_step_id[MCODE_ASK_STEP_ID_MAX];
    char ask_option_id[MCODE_ASK_OPT_ID_MAX];
    int ask_option_idx;
    bool start_voice_record;
    bool stop_and_send_voice;
    bool cancel_voice_record;
    bool send_status;
    bool update_backlight;
    uint8_t target_backlight_pct;
    bool ui_dirty;
} mcode_state_effects_t;

typedef struct {
    mcode_settings_t settings;
    mcode_growth_stats_t stats;
    mcode_view_t view;

    // Home cursor: 0 = Companion Stage Card (tap OK -> Settings),
    // 1..message_count = Speech Cards (tap OK -> Full Detail!)
    uint8_t home_cursor;
    uint8_t settings_cursor;

    // BLE & Bunny live state
    bool ble_connected;
    bool ble_encrypted;
    bool has_live_heartbeat;
    uint64_t last_heartbeat_ms;
    uint32_t passkey_code;
    char adv_name[MCODE_NAME_MAX];

    uint32_t active_spaces;
    uint32_t running_tasks;
    uint32_t waiting_tasks;
    bool is_streaming;
    bool voice_sending;
    bool pending_reply_xp;

    // Transient cute reaction (Heart / Level-Up Celebrate)
    mcode_anim_state_t transient_anim;
    uint64_t transient_until_ms;

    // Chat bubble timeline (oldest..newest) + full untruncated latest reply for 14-page Detail Reader
    size_t message_count;
    mcode_chat_msg_t messages[MCODE_MAX_MESSAGES];
    char full_reply[MCODE_FULL_REPLY_MAX];

    // Paginated detail reader for the opened bubble
    size_t detail_msg_idx;
    mcode_msg_role_t detail_role;
    size_t detail_line_count;
    char detail_lines[MCODE_DETAIL_MAX_LINES][MCODE_DETAIL_LINE_BYTES];
    uint8_t detail_page;

    // Live Hold-to-Talk telemetry
    uint8_t mic_level_pct;
    uint32_t record_elapsed_ms;

    // Permission approval state
    mcode_prompt_t active_prompt;
    uint8_t prompt_hint_scroll;
    char last_decided_prompt_id[MCODE_PROMPT_ID_MAX];

    // ask_user (questionnaire_requests) interactive state
    mcode_question_t active_question;
    uint8_t ask_cursor;
    uint8_t ask_q_page;
    size_t ask_q_line_count;
    char ask_q_lines[MCODE_ASK_Q_MAX_LINES][MCODE_DETAIL_LINE_BYTES];
    char last_answered_ask_key[88];

    // Hardware telemetry
    int battery_soc;
    int battery_mv;
    uint32_t uptime_sec;
    uint32_t free_heap_bytes;
} mcode_app_state_t;

void mcode_settings_defaults(mcode_settings_t *settings);
void mcode_stats_defaults(mcode_growth_stats_t *stats);
uint32_t mcode_xp_progress_permille(uint32_t total_xp);
const char *mcode_persona_name(mcode_persona_t persona, mcode_lang_t lang);
const char *mcode_rank_title(uint32_t level, mcode_lang_t lang);

size_t mcode_paginate_utf8(const char *text,
                           char out_lines[][MCODE_DETAIL_LINE_BYTES],
                           size_t max_lines,
                           size_t max_halfwidth_cols);
void mcode_format_bubble_preview(const char *text, char *out_preview,
                                 size_t out_cap, size_t max_halfwidth_cols);

void mcode_state_init(mcode_app_state_t *st, const mcode_settings_t *loaded_settings,
                      const mcode_growth_stats_t *loaded_stats, uint64_t now_ms);
mcode_anim_state_t mcode_state_active_anim(const mcode_app_state_t *st, uint64_t now_ms);
uint8_t mcode_state_detail_total_pages(const mcode_app_state_t *st);
uint8_t mcode_state_ask_q_total_pages(const mcode_app_state_t *st);

void mcode_state_on_ble_connected(mcode_app_state_t *st, uint64_t now_ms,
                                  mcode_state_effects_t *fx);
void mcode_state_on_ble_disconnected(mcode_app_state_t *st, uint64_t now_ms,
                                     mcode_state_effects_t *fx);
void mcode_state_on_ble_encryption(mcode_app_state_t *st, bool encrypted, uint64_t now_ms,
                                   mcode_state_effects_t *fx);
void mcode_state_on_ble_passkey(mcode_app_state_t *st, uint32_t passkey, uint64_t now_ms,
                                mcode_state_effects_t *fx);
void mcode_state_on_wire_event(mcode_app_state_t *st, const mcode_wire_event_t *ev,
                               uint64_t now_ms, mcode_state_effects_t *fx);
void mcode_state_on_key(mcode_app_state_t *st, mcode_key_input_t key,
                        uint64_t now_ms, mcode_state_effects_t *fx);
void mcode_state_on_tick(mcode_app_state_t *st, uint64_t now_ms,
                         mcode_state_effects_t *fx);
