// main/mcode_buddy_types.h
// Cyber-Deck Companion Stage + Level/XP + Streaming Speech Card + Hold-to-Talk + ask_user Card types.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MCODE_NAME_MAX               24U
#define MCODE_MSG_TEXT_MAX           480U
#define MCODE_FULL_REPLY_MAX         2600U
#define MCODE_MAX_MESSAGES           4U
#define MCODE_VISIBLE_BUBBLES        2U
#define MCODE_PROMPT_ID_MAX          48U
#define MCODE_PROMPT_TOOL_MAX        28U
#define MCODE_PROMPT_HINT_MAX        192U
#define MCODE_CMD_NAME_MAX           24U

#define MCODE_ASK_ID_MAX             48U
#define MCODE_ASK_STEP_ID_MAX        36U
#define MCODE_ASK_TITLE_MAX          48U
#define MCODE_ASK_QUESTION_MAX       280U
#define MCODE_ASK_OPT_ID_MAX         36U
#define MCODE_ASK_OPT_LABEL_MAX      72U
#define MCODE_ASK_MAX_OPTIONS        4U
#define MCODE_ASK_Q_LINES_PER_PAGE   3U
#define MCODE_ASK_Q_MAX_LINES        12U

#define MCODE_DETAIL_LINES_PER_PAGE  6U
#define MCODE_DETAIL_MAX_LINES       84U
#define MCODE_DETAIL_LINE_BYTES      48U

#define MCODE_HEARTBEAT_TIMEOUT_MS   30000ULL
#define MCODE_TRANSIENT_ANIM_MS      3200ULL
#define MCODE_XP_PER_LEVEL           100U
#define MCODE_VOICE_MAX_ADPCM_BYTES  32000U  // 8.0s @ 8kHz 4-bit IMA-ADPCM

typedef enum {
    MCODE_LANG_ZH = 0,
    MCODE_LANG_EN = 1,
} mcode_lang_t;

typedef enum {
    MCODE_PERSONA_BUNNY = 0, // 机甲兔 Bunny
    MCODE_PERSONA_NEKO  = 1, // 终端猫 Neko
    MCODE_PERSONA_CLAW  = 2, // 赛博蟹 Claw
    MCODE_PERSONA_MBOT  = 3, // 矩阵核 M-Bot
    MCODE_PERSONA_COUNT = 4
} mcode_persona_t;

typedef enum {
    MCODE_ANIM_SLEEP = 0,     // Offline resting Zzz
    MCODE_ANIM_IDLE,          // Connected & blinking cutely
    MCODE_ANIM_LISTENING,     // Hold-to-Talk listening to your voice
    MCODE_ANIM_BUSY,          // Bunny thinking / streaming reply
    MCODE_ANIM_ATTENTION,     // Permission or ask_user question waiting
    MCODE_ANIM_HEART,         // Happy heart reaction (new reply / interaction)
    MCODE_ANIM_CELEBRATE,     // Level-up confetti celebration!
    MCODE_ANIM_COUNT
} mcode_anim_state_t;

typedef enum {
    MCODE_ROLE_ASSISTANT = 0, // Bunny
    MCODE_ROLE_USER      = 1, // You
} mcode_msg_role_t;

typedef struct {
    mcode_msg_role_t role;
    char text[MCODE_MSG_TEXT_MAX];
} mcode_chat_msg_t;

typedef enum {
    MCODE_VIEW_HOME = 0,      // Companion Stage + Lv/XP + Speech Card
    MCODE_VIEW_DETAIL,        // Full paginated reader for selected bubble
    MCODE_VIEW_RECORDING,     // Hold-to-Talk live voice wave meter
    MCODE_VIEW_SETTINGS,      // Bilingual settings (Lang / Persona / Auto-Allow / Sound / Brightness)
    MCODE_VIEW_APPROVAL,      // Permission confirmation (when auto_approve is false)
    MCODE_VIEW_QUESTION,      // ask_user (questionnaire_requests) interactive options card
    MCODE_VIEW_PASSKEY,       // BLE 6-digit passkey
} mcode_view_t;

typedef enum {
    MCODE_SETTING_LANGUAGE = 0,     // 中文 / English
    MCODE_SETTING_PERSONA,          // Bunny / Neko / Claw / M-Bot
    MCODE_SETTING_AUTO_APPROVE,     // 始终允许 / 手动确认
    MCODE_SETTING_SOUND,            // 开启 / 静音
    MCODE_SETTING_BRIGHTNESS,       // 100% / 75% / 50% / 25%
    MCODE_SETTING_BACK,             // 返回 / Back
    MCODE_SETTING_COUNT
} mcode_setting_item_t;

typedef enum {
    MCODE_DECISION_ONCE   = 0,
    MCODE_DECISION_DENY   = 1,
    MCODE_DECISION_ALWAYS = 2,
} mcode_decision_t;

typedef enum {
    MCODE_BLE_PREFIX_MCODE = 0,
} mcode_ble_prefix_t;

typedef enum {
    MCODE_SFX_NONE = 0,
    MCODE_SFX_CLICK,
    MCODE_SFX_ALERT,
    MCODE_SFX_APPROVE,
    MCODE_SFX_DENY,
    MCODE_SFX_LEVEL_UP,
} mcode_sfx_id_t;

typedef enum {
    MCODE_KEY_UP_CLICK = 0,
    MCODE_KEY_DOWN_CLICK,
    MCODE_KEY_OK_CLICK,
    MCODE_KEY_OK_LONG,       // Starts Hold-to-Talk on Home, scrolls question on Question, or Always-Allow on Approval
    MCODE_KEY_OK_RELEASE,    // Ends Hold-to-Talk recording and sends voice to Bunny
    MCODE_KEY_MENU_LONG,     // Long-press UP or DOWN: opens Settings on Home, or dismisses ask_user on Question
} mcode_key_input_t;

typedef struct {
    mcode_lang_t lang;
    mcode_persona_t persona;
    bool auto_approve;
    bool sound_enabled;
    uint8_t brightness_pct;
    bool ble_enabled;
    mcode_ble_prefix_t ble_prefix;
    bool ble_require_encryption;
    char device_label[MCODE_NAME_MAX];
} mcode_settings_t;

typedef struct {
    uint32_t total_xp;        // Every 100 XP = +1 Level!
    uint32_t level;
    uint32_t voice_sent;
    uint32_t approvals;
} mcode_growth_stats_t;

typedef struct {
    bool present;
    char id[MCODE_PROMPT_ID_MAX];
    char tool[MCODE_PROMPT_TOOL_MAX];
    char hint[MCODE_PROMPT_HINT_MAX];
} mcode_prompt_t;

typedef struct {
    char id[MCODE_ASK_OPT_ID_MAX];
    char label[MCODE_ASK_OPT_LABEL_MAX];
} mcode_ask_option_t;

typedef struct {
    bool present;
    char id[MCODE_ASK_ID_MAX];
    char step_id[MCODE_ASK_STEP_ID_MAX];
    char title[MCODE_ASK_TITLE_MAX];
    char question[MCODE_ASK_QUESTION_MAX];
    size_t option_count;
    mcode_ask_option_t options[MCODE_ASK_MAX_OPTIONS];
} mcode_question_t;

typedef struct {
    uint32_t active_spaces;
    uint32_t running_tasks;
    uint32_t waiting_tasks;
    uint64_t host_tokens;
    bool streaming;
    size_t message_count;
    mcode_chat_msg_t messages[MCODE_MAX_MESSAGES];
    char fallback_reply[MCODE_FULL_REPLY_MAX];
    mcode_prompt_t prompt;
    mcode_question_t ask;
} mcode_heartbeat_t;

typedef enum {
    MCODE_EVT_HEARTBEAT = 0,
    MCODE_EVT_TIME_SYNC,
    MCODE_EVT_CMD_STATUS,
    MCODE_EVT_CMD_UNPAIR,
    MCODE_EVT_CMD_UNSUPPORTED,
} mcode_wire_event_type_t;

typedef struct {
    mcode_wire_event_type_t type;
    char cmd_name[MCODE_CMD_NAME_MAX];
    mcode_heartbeat_t heartbeat;
} mcode_wire_event_t;
