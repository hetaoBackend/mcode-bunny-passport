// main/mcode_buddy_state.c
#include "mcode_buddy_state.h"
#include "mcode_buddy_protocol.h"
#include <stdio.h>
#include <string.h>

#define DETAIL_MAX_COLS  26U
#define ASK_Q_MAX_COLS   25U

static void effects_clear(mcode_state_effects_t *fx)
{
    if (fx) memset(fx, 0, sizeof(*fx));
}

void mcode_settings_defaults(mcode_settings_t *settings)
{
    if (!settings) return;
    memset(settings, 0, sizeof(*settings));
    settings->lang = MCODE_LANG_ZH;
    settings->persona = MCODE_PERSONA_BUNNY;
    settings->auto_approve = true;
    settings->sound_enabled = true;
    settings->brightness_pct = 100U;
    settings->ble_enabled = true;
    settings->ble_prefix = MCODE_BLE_PREFIX_MCODE;
    settings->ble_require_encryption = false;
    (void)snprintf(settings->device_label, sizeof(settings->device_label), "Bunny Buddy");
}

void mcode_stats_defaults(mcode_growth_stats_t *stats)
{
    if (!stats) return;
    memset(stats, 0, sizeof(*stats));
    stats->level = 1U;
}

uint32_t mcode_xp_progress_permille(uint32_t total_xp)
{
    return ((total_xp % MCODE_XP_PER_LEVEL) * 1000U) / MCODE_XP_PER_LEVEL;
}

const char *mcode_persona_name(mcode_persona_t persona, mcode_lang_t lang)
{
    const bool en = (lang == MCODE_LANG_EN);
    switch (persona) {
    case MCODE_PERSONA_NEKO:  return en ? "Neko"  : "终端猫";
    case MCODE_PERSONA_CLAW:  return en ? "Claw"  : "赛博蟹";
    case MCODE_PERSONA_MBOT:  return en ? "M-Bot" : "矩阵核";
    case MCODE_PERSONA_BUNNY:
    default:                  return en ? "Bunny" : "机甲兔";
    }
}

const char *mcode_rank_title(uint32_t level, mcode_lang_t lang)
{
    const bool en = (lang == MCODE_LANG_EN);
    if (level >= 20U) return en ? "Archon"     : "架构主脑";
    if (level >= 12U) return en ? "Pilot"      : "领航搭子";
    if (level >= 7U)  return en ? "Partner"    : "全栈拍档";
    if (level >= 4U)  return en ? "Sidekick"   : "熟手助理";
    if (level >= 2U)  return en ? "Apprentice" : "见习伙伴";
    return en ? "Rookie" : "初醒新星";
}

static void award_xp(mcode_app_state_t *st, uint32_t add_xp, uint64_t now_ms,
                     mcode_state_effects_t *fx)
{
    if (add_xp == 0U) return;
    st->stats.total_xp += add_xp;
    const uint32_t new_lvl = 1U + (st->stats.total_xp / MCODE_XP_PER_LEVEL);
    if (new_lvl > st->stats.level) {
        st->stats.level = new_lvl;
        st->transient_anim = MCODE_ANIM_CELEBRATE;
        st->transient_until_ms = now_ms + MCODE_TRANSIENT_ANIM_MS;
        if (fx && st->settings.sound_enabled) {
            fx->sfx = MCODE_SFX_LEVEL_UP;
        }
    } else {
        st->transient_anim = MCODE_ANIM_HEART;
        st->transient_until_ms = now_ms + 2000ULL;
    }
    if (fx) fx->persist_stats = true;
}

void mcode_format_bubble_preview(const char *text, char *out_preview,
                                 size_t out_cap, size_t max_halfwidth_cols)
{
    if (!out_preview || out_cap == 0U) return;
    out_preview[0] = '\0';
    if (!text || text[0] == '\0') return;

    size_t i = 0U;
    const size_t n = strlen(text);
    size_t out_pos = 0U;
    size_t cols = 0U;
    bool truncated = false;

    while (i < n && text[i] == ' ') i++;

    while (i < n) {
        const uint8_t b = (uint8_t)text[i];
        if (b == '\n' || b == '\r') {
            if (out_pos > 0U && out_preview[out_pos - 1U] != ' ') {
                if (cols + 1U > max_halfwidth_cols || out_pos + 4U >= out_cap) {
                    truncated = true;
                    break;
                }
                out_preview[out_pos++] = ' ';
                cols += 1U;
            }
            i++;
            continue;
        }

        size_t seq_len = 1U;
        size_t char_cols = 1U;
        if ((b & 0x80U) == 0U) { seq_len = 1U; char_cols = 1U; }
        else if ((b & 0xE0U) == 0xC0U) { seq_len = 2U; char_cols = 2U; }
        else if ((b & 0xF0U) == 0xE0U) { seq_len = 3U; char_cols = 2U; }
        else if ((b & 0xF8U) == 0xF0U) { seq_len = 4U; char_cols = 2U; }
        else { i++; continue; }

        if (i + seq_len > n) break;
        if (cols + char_cols > max_halfwidth_cols || out_pos + seq_len + 4U >= out_cap) {
            truncated = true;
            break;
        }
        memcpy(out_preview + out_pos, text + i, seq_len);
        out_pos += seq_len;
        cols += char_cols;
        i += seq_len;
    }

    if (truncated && out_pos + 3U < out_cap) {
        memcpy(out_preview + out_pos, "...", 3U);
        out_pos += 3U;
    }
    out_preview[out_pos] = '\0';
}

size_t mcode_paginate_utf8(const char *text,
                           char out_lines[][MCODE_DETAIL_LINE_BYTES],
                           size_t max_lines,
                           size_t max_halfwidth_cols)
{
    if (!out_lines || max_lines == 0U) return 0U;
    for (size_t i = 0U; i < max_lines; ++i) out_lines[i][0] = '\0';
    if (!text || text[0] == '\0') return 0U;

    size_t line_idx = 0U;
    size_t byte_pos = 0U;
    size_t col_used = 0U;
    size_t i = 0U;
    const size_t n = strlen(text);

    while (i < n && line_idx < max_lines) {
        const uint8_t b = (uint8_t)text[i];
        if (b == '\n') {
            i++;
            if (byte_pos > 0U) {
                out_lines[line_idx][byte_pos] = '\0';
                line_idx++;
                byte_pos = 0U;
                col_used = 0U;
            }
            continue;
        }
        if (b == ' ' && byte_pos == 0U) { i++; continue; }

        size_t seq_len = 1U;
        size_t char_cols = 1U;
        if ((b & 0x80U) == 0U) { seq_len = 1U; char_cols = 1U; }
        else if ((b & 0xE0U) == 0xC0U) { seq_len = 2U; char_cols = 2U; }
        else if ((b & 0xF0U) == 0xE0U) { seq_len = 3U; char_cols = 2U; }
        else if ((b & 0xF8U) == 0xF0U) { seq_len = 4U; char_cols = 2U; }
        else { i++; continue; }

        if (i + seq_len > n) break;

        if (col_used + char_cols > max_halfwidth_cols ||
            byte_pos + seq_len >= MCODE_DETAIL_LINE_BYTES) {
            out_lines[line_idx][byte_pos] = '\0';
            line_idx++;
            byte_pos = 0U;
            col_used = 0U;
            if (line_idx >= max_lines) break;
            if (b == ' ') { i++; continue; }
        }

        memcpy(out_lines[line_idx] + byte_pos, text + i, seq_len);
        byte_pos += seq_len;
        out_lines[line_idx][byte_pos] = '\0';
        col_used += char_cols;
        i += seq_len;
    }

    if (byte_pos > 0U && line_idx < max_lines) {
        out_lines[line_idx][byte_pos] = '\0';
        line_idx++;
    }
    return line_idx;
}

uint8_t mcode_state_detail_total_pages(const mcode_app_state_t *st)
{
    if (!st || st->detail_line_count == 0U) return 1U;
    return (uint8_t)((st->detail_line_count + MCODE_DETAIL_LINES_PER_PAGE - 1U) /
                     MCODE_DETAIL_LINES_PER_PAGE);
}

uint8_t mcode_state_ask_q_total_pages(const mcode_app_state_t *st)
{
    if (!st || st->ask_q_line_count == 0U) return 1U;
    return (uint8_t)((st->ask_q_line_count + MCODE_ASK_Q_LINES_PER_PAGE - 1U) /
                     MCODE_ASK_Q_LINES_PER_PAGE);
}

static void build_ask_key(const mcode_question_t *ask, char *out_key, size_t cap)
{
    (void)snprintf(out_key, cap, "%s:%s", ask->id, ask->step_id);
}

static void set_welcome_bubble(mcode_app_state_t *st)
{
    st->message_count = 1U;
    st->messages[0].role = MCODE_ROLE_ASSISTANT;
    if (st->settings.lang == MCODE_LANG_EN) {
        (void)snprintf(st->messages[0].text, sizeof(st->messages[0].text),
                       "Hold OK to talk directly to Bunny! Streaming replies and option cards show right here.");
    } else {
        (void)snprintf(st->messages[0].text, sizeof(st->messages[0].text),
                       "按住确定键即可对 Bunny 说话！语音直传、流式回复与确认选项都会实时显示在屏幕。");
    }
    st->home_cursor = 1U;
}

void mcode_state_init(mcode_app_state_t *st, const mcode_settings_t *loaded_settings,
                      const mcode_growth_stats_t *loaded_stats, uint64_t now_ms)
{
    (void)now_ms;
    if (!st) return;
    memset(st, 0, sizeof(*st));

    if (loaded_settings) st->settings = *loaded_settings;
    else mcode_settings_defaults(&st->settings);

    if ((unsigned)st->settings.lang > 1U) st->settings.lang = MCODE_LANG_ZH;
    if ((unsigned)st->settings.persona >= (unsigned)MCODE_PERSONA_COUNT) {
        st->settings.persona = MCODE_PERSONA_BUNNY;
    }
    if (st->settings.brightness_pct < 20U || st->settings.brightness_pct > 100U) {
        st->settings.brightness_pct = 100U;
    }
    st->settings.ble_enabled = true;

    if (loaded_stats) st->stats = *loaded_stats;
    else mcode_stats_defaults(&st->stats);
    st->stats.level = 1U + (st->stats.total_xp / MCODE_XP_PER_LEVEL);

    st->view = MCODE_VIEW_HOME;
    st->battery_soc = -1;
    st->battery_mv = -1;

    (void)snprintf(st->adv_name, sizeof(st->adv_name), "MCode-READY");
    set_welcome_bubble(st);
}

mcode_anim_state_t mcode_state_active_anim(const mcode_app_state_t *st, uint64_t now_ms)
{
    if (!st) return MCODE_ANIM_SLEEP;
    if (st->view == MCODE_VIEW_RECORDING) return MCODE_ANIM_LISTENING;
    if (st->view == MCODE_VIEW_APPROVAL || st->view == MCODE_VIEW_QUESTION) {
        return MCODE_ANIM_ATTENTION;
    }
    if (st->transient_until_ms > now_ms && st->transient_anim == MCODE_ANIM_CELEBRATE) {
        return MCODE_ANIM_CELEBRATE;
    }
    if (!st->ble_connected || !st->has_live_heartbeat) return MCODE_ANIM_SLEEP;
    if (st->voice_sending || st->is_streaming || st->running_tasks > 0U) return MCODE_ANIM_BUSY;
    if (st->transient_until_ms > now_ms) return st->transient_anim;
    return MCODE_ANIM_IDLE;
}

void mcode_state_on_ble_connected(mcode_app_state_t *st, uint64_t now_ms,
                                  mcode_state_effects_t *fx)
{
    effects_clear(fx);
    if (!st) return;
    st->ble_connected = true;
    st->last_heartbeat_ms = now_ms;
    if (fx) fx->ui_dirty = true;
}

void mcode_state_on_ble_disconnected(mcode_app_state_t *st, uint64_t now_ms,
                                     mcode_state_effects_t *fx)
{
    (void)now_ms;
    effects_clear(fx);
    if (!st) return;
    st->ble_connected = false;
    st->ble_encrypted = false;
    st->has_live_heartbeat = false;
    st->running_tasks = 0U;
    st->waiting_tasks = 0U;
    st->is_streaming = false;
    st->voice_sending = false;
    st->pending_reply_xp = false;
    memset(&st->active_prompt, 0, sizeof(st->active_prompt));
    memset(&st->active_question, 0, sizeof(st->active_question));
    if (st->view == MCODE_VIEW_APPROVAL || st->view == MCODE_VIEW_QUESTION ||
        st->view == MCODE_VIEW_PASSKEY  || st->view == MCODE_VIEW_RECORDING) {
        st->view = MCODE_VIEW_HOME;
    }
    if (fx) fx->ui_dirty = true;
}

void mcode_state_on_ble_encryption(mcode_app_state_t *st, bool encrypted, uint64_t now_ms,
                                   mcode_state_effects_t *fx)
{
    (void)now_ms;
    effects_clear(fx);
    if (!st) return;
    st->ble_encrypted = encrypted;
    if (st->view == MCODE_VIEW_PASSKEY) st->view = MCODE_VIEW_HOME;
    if (fx) fx->ui_dirty = true;
}

void mcode_state_on_ble_passkey(mcode_app_state_t *st, uint32_t passkey, uint64_t now_ms,
                                mcode_state_effects_t *fx)
{
    (void)now_ms;
    effects_clear(fx);
    if (!st) return;
    st->passkey_code = passkey % 1000000U;
    st->view = MCODE_VIEW_PASSKEY;
    if (fx) {
        if (st->settings.sound_enabled) fx->sfx = MCODE_SFX_ALERT;
        fx->ui_dirty = true;
    }
}

static bool messages_changed(const mcode_app_state_t *st, const mcode_heartbeat_t *hb)
{
    if (st->message_count != hb->message_count) return true;
    for (size_t i = 0U; i < hb->message_count; ++i) {
        if (st->messages[i].role != hb->messages[i].role ||
            strcmp(st->messages[i].text, hb->messages[i].text) != 0) {
            return true;
        }
    }
    return false;
}

static const char *resolve_bubble_full_text(const mcode_app_state_t *st, size_t msg_idx)
{
    if (msg_idx + 1U == st->message_count &&
        st->messages[msg_idx].role == MCODE_ROLE_ASSISTANT &&
        st->full_reply[0] != '\0') {
        return st->full_reply;
    }
    return st->messages[msg_idx].text;
}

static void open_bubble_detail(mcode_app_state_t *st, size_t msg_idx)
{
    if (msg_idx >= st->message_count) return;
    st->detail_msg_idx = msg_idx;
    st->detail_role = st->messages[msg_idx].role;
    const char *src_text = resolve_bubble_full_text(st, msg_idx);
    st->detail_line_count = mcode_paginate_utf8(
        src_text,
        st->detail_lines,
        MCODE_DETAIL_MAX_LINES,
        DETAIL_MAX_COLS);
    st->detail_page = 0U;
    st->view = MCODE_VIEW_DETAIL;
}

static void refresh_live_detail_if_open(mcode_app_state_t *st)
{
    if (st->view != MCODE_VIEW_DETAIL || st->message_count == 0U) return;
    const uint8_t prev_total = mcode_state_detail_total_pages(st);
    const bool was_at_tail = (st->detail_page + 1U >= prev_total);
    const size_t idx = st->message_count - 1U;
    st->detail_msg_idx = idx;
    st->detail_role = st->messages[idx].role;
    const char *src_text = resolve_bubble_full_text(st, idx);
    st->detail_line_count = mcode_paginate_utf8(
        src_text,
        st->detail_lines,
        MCODE_DETAIL_MAX_LINES,
        DETAIL_MAX_COLS);
    const uint8_t new_total = mcode_state_detail_total_pages(st);
    if (was_at_tail && new_total > 0U) {
        st->detail_page = (uint8_t)(new_total - 1U);
    } else if (st->detail_page >= new_total && new_total > 0U) {
        st->detail_page = (uint8_t)(new_total - 1U);
    }
}

void mcode_state_on_wire_event(mcode_app_state_t *st, const mcode_wire_event_t *ev,
                               uint64_t now_ms, mcode_state_effects_t *fx)
{
    effects_clear(fx);
    if (!st || !ev) return;

    if (ev->type == MCODE_EVT_HEARTBEAT) {
        const mcode_heartbeat_t *hb = &ev->heartbeat;
        const bool had_hb = st->has_live_heartbeat;
        st->ble_connected = true;
        st->has_live_heartbeat = true;
        st->last_heartbeat_ms = now_ms;
        st->active_spaces = hb->active_spaces;
        st->running_tasks = hb->running_tasks;
        st->waiting_tasks = hb->waiting_tasks;
        st->is_streaming = hb->streaming;

        const bool full_reply_changed =
            (hb->fallback_reply[0] != '\0' && strcmp(st->full_reply, hb->fallback_reply) != 0) ||
            (hb->fallback_reply[0] == '\0' && st->full_reply[0] != '\0');
        if (hb->fallback_reply[0] != '\0') {
            mcode_utf8_copy_trunc(st->full_reply, sizeof(st->full_reply),
                                  hb->fallback_reply, strlen(hb->fallback_reply));
        } else {
            st->full_reply[0] = '\0';
        }

        if (hb->message_count > 0U && (messages_changed(st, hb) || full_reply_changed)) {
            const bool new_assistant_reply =
                had_hb &&
                hb->messages[hb->message_count - 1U].role == MCODE_ROLE_ASSISTANT &&
                (st->message_count == 0U ||
                 strcmp(hb->messages[hb->message_count - 1U].text,
                        st->messages[st->message_count - 1U].text) != 0);

            st->message_count = hb->message_count;
            for (size_t i = 0U; i < hb->message_count; ++i) {
                st->messages[i] = hb->messages[i];
            }
            st->home_cursor = (uint8_t)st->message_count; // focus newest speech card!
            if (new_assistant_reply) {
                st->voice_sending = false;
                if (hb->streaming || hb->running_tasks > 0U) {
                    st->pending_reply_xp = true;
                } else {
                    st->pending_reply_xp = false;
                    award_xp(st, 30U, now_ms, fx);
                }
            }
            refresh_live_detail_if_open(st);
        }

        if (!hb->streaming && hb->running_tasks == 0U) {
            st->voice_sending = false;
            if (st->pending_reply_xp) {
                st->pending_reply_xp = false;
                award_xp(st, 30U, now_ms, fx);
            }
        }

        // 1. ask_user (questionnaire_requests) takes highest UI priority (never auto-skipped!)
        if (hb->ask.present) {
            char incoming_key[88];
            build_ask_key(&hb->ask, incoming_key, sizeof(incoming_key));
            const bool already_answered =
                (st->last_answered_ask_key[0] != '\0' &&
                 strcmp(st->last_answered_ask_key, incoming_key) == 0);

            char active_key[88] = {0};
            if (st->active_question.present) {
                build_ask_key(&st->active_question, active_key, sizeof(active_key));
            }
            const bool same_active = (st->active_question.present &&
                                      strcmp(active_key, incoming_key) == 0);

            if (!already_answered && !same_active && st->view != MCODE_VIEW_RECORDING) {
                st->active_question = hb->ask;
                st->ask_cursor = 0U;
                st->ask_q_page = 0U;
                st->ask_q_line_count = mcode_paginate_utf8(
                    st->active_question.question,
                    st->ask_q_lines,
                    MCODE_ASK_Q_MAX_LINES,
                    ASK_Q_MAX_COLS);
                st->voice_sending = false;
                st->view = MCODE_VIEW_QUESTION;
                if (fx && st->settings.sound_enabled) fx->sfx = MCODE_SFX_ALERT;
            }
        } else if (st->view == MCODE_VIEW_QUESTION) {
            memset(&st->active_question, 0, sizeof(st->active_question));
            st->view = MCODE_VIEW_HOME;
        }

        // 2. PermissionRequest (auto-approved when settings.auto_approve is true)
        if (hb->prompt.present) {
            const bool decided = (st->last_decided_prompt_id[0] != '\0' &&
                                  strcmp(st->last_decided_prompt_id, hb->prompt.id) == 0);
            const bool same = (st->active_prompt.present &&
                               strcmp(st->active_prompt.id, hb->prompt.id) == 0);
            if (!decided && !same) {
                if (st->settings.auto_approve) {
                    mcode_utf8_copy_trunc(st->last_decided_prompt_id,
                                          sizeof(st->last_decided_prompt_id),
                                          hb->prompt.id, strlen(hb->prompt.id));
                    st->stats.approvals++;
                    award_xp(st, 15U, now_ms, fx);
                    if (fx) {
                        fx->send_permission = true;
                        fx->permission_decision = MCODE_DECISION_ALWAYS;
                        mcode_utf8_copy_trunc(fx->permission_id, sizeof(fx->permission_id),
                                              hb->prompt.id, strlen(hb->prompt.id));
                    }
                } else if (st->view != MCODE_VIEW_RECORDING &&
                           st->view != MCODE_VIEW_QUESTION) {
                    st->active_prompt = hb->prompt;
                    st->prompt_hint_scroll = 0U;
                    st->view = MCODE_VIEW_APPROVAL;
                    if (fx && st->settings.sound_enabled) fx->sfx = MCODE_SFX_ALERT;
                }
            }
        } else if (st->view == MCODE_VIEW_APPROVAL) {
            memset(&st->active_prompt, 0, sizeof(st->active_prompt));
            st->view = MCODE_VIEW_HOME;
        }

        if (fx) fx->ui_dirty = true;
    }
}

void mcode_state_on_key(mcode_app_state_t *st, mcode_key_input_t key,
                        uint64_t now_ms, mcode_state_effects_t *fx)
{
    effects_clear(fx);
    if (!st) return;

    // RELEASE ends Hold-to-Talk recording and awards voice XP!
    if (key == MCODE_KEY_OK_RELEASE) {
        if (st->view == MCODE_VIEW_RECORDING) {
            st->view = MCODE_VIEW_HOME;
            st->voice_sending = true;
            st->stats.voice_sent++;
            fx->stop_and_send_voice = true;
            award_xp(st, 35U, now_ms, fx);
            if (fx->sfx == MCODE_SFX_NONE && st->settings.sound_enabled) {
                fx->sfx = MCODE_SFX_CLICK;
            }
            fx->ui_dirty = true;
        }
        return;
    }

    if (st->view == MCODE_VIEW_RECORDING) {
        if (key == MCODE_KEY_DOWN_CLICK) {
            st->view = MCODE_VIEW_HOME;
            st->voice_sending = false;
            fx->cancel_voice_record = true;
            if (st->settings.sound_enabled) fx->sfx = MCODE_SFX_DENY;
            fx->ui_dirty = true;
        }
        return;
    }

    if (st->view == MCODE_VIEW_PASSKEY) {
        if (key == MCODE_KEY_DOWN_CLICK || key == MCODE_KEY_OK_CLICK) {
            st->view = MCODE_VIEW_HOME;
            fx->ui_dirty = true;
        }
        return;
    }

    if (st->view == MCODE_VIEW_QUESTION) {
        const size_t nopts = st->active_question.option_count;
        const uint8_t qpages = mcode_state_ask_q_total_pages(st);
        if (key == MCODE_KEY_UP_CLICK && nopts > 0U) {
            st->ask_cursor = (uint8_t)((st->ask_cursor + nopts - 1U) % nopts);
            if (st->settings.sound_enabled) fx->sfx = MCODE_SFX_CLICK;
            fx->ui_dirty = true;
        } else if (key == MCODE_KEY_DOWN_CLICK && nopts > 0U) {
            st->ask_cursor = (uint8_t)((st->ask_cursor + 1U) % nopts);
            if (st->settings.sound_enabled) fx->sfx = MCODE_SFX_CLICK;
            fx->ui_dirty = true;
        } else if (key == MCODE_KEY_OK_LONG && qpages > 1U) {
            st->ask_q_page = (uint8_t)((st->ask_q_page + 1U) % qpages);
            if (st->settings.sound_enabled) fx->sfx = MCODE_SFX_CLICK;
            fx->ui_dirty = true;
        } else if ((key == MCODE_KEY_OK_CLICK || key == MCODE_KEY_OK_LONG) && nopts > 0U) {
            const size_t sel = (st->ask_cursor < nopts) ? (size_t)st->ask_cursor : 0U;
            build_ask_key(&st->active_question, st->last_answered_ask_key,
                          sizeof(st->last_answered_ask_key));
            fx->send_ask_reply = true;
            mcode_utf8_copy_trunc(fx->ask_id, sizeof(fx->ask_id),
                                  st->active_question.id, strlen(st->active_question.id));
            mcode_utf8_copy_trunc(fx->ask_step_id, sizeof(fx->ask_step_id),
                                  st->active_question.step_id, strlen(st->active_question.step_id));
            mcode_utf8_copy_trunc(fx->ask_option_id, sizeof(fx->ask_option_id),
                                  st->active_question.options[sel].id,
                                  strlen(st->active_question.options[sel].id));
            fx->ask_option_idx = (int)sel;
            memset(&st->active_question, 0, sizeof(st->active_question));
            st->view = MCODE_VIEW_HOME;
            st->voice_sending = true;
            st->stats.approvals++;
            award_xp(st, 25U, now_ms, fx);
            if (fx->sfx == MCODE_SFX_NONE && st->settings.sound_enabled) {
                fx->sfx = MCODE_SFX_APPROVE;
            }
            fx->ui_dirty = true;
        } else if (key == MCODE_KEY_MENU_LONG) {
            build_ask_key(&st->active_question, st->last_answered_ask_key,
                          sizeof(st->last_answered_ask_key));
            fx->send_ask_reply = true;
            mcode_utf8_copy_trunc(fx->ask_id, sizeof(fx->ask_id),
                                  st->active_question.id, strlen(st->active_question.id));
            mcode_utf8_copy_trunc(fx->ask_step_id, sizeof(fx->ask_step_id),
                                  st->active_question.step_id, strlen(st->active_question.step_id));
            fx->ask_option_id[0] = '\0';
            fx->ask_option_idx = -1;
            memset(&st->active_question, 0, sizeof(st->active_question));
            st->view = MCODE_VIEW_HOME;
            if (st->settings.sound_enabled) fx->sfx = MCODE_SFX_DENY;
            fx->ui_dirty = true;
        }
        return;
    }

    if (st->view == MCODE_VIEW_APPROVAL) {
        if (key == MCODE_KEY_UP_CLICK) {
            st->prompt_hint_scroll = (uint8_t)((st->prompt_hint_scroll + 1U) % 4U);
            fx->ui_dirty = true;
        } else if (key == MCODE_KEY_OK_CLICK || key == MCODE_KEY_OK_LONG) {
            const bool enable_always = (key == MCODE_KEY_OK_LONG);
            if (enable_always) {
                st->settings.auto_approve = true;
                fx->persist_settings = true;
            }
            mcode_utf8_copy_trunc(st->last_decided_prompt_id, sizeof(st->last_decided_prompt_id),
                                  st->active_prompt.id, strlen(st->active_prompt.id));
            fx->send_permission = true;
            fx->permission_decision = enable_always ? MCODE_DECISION_ALWAYS : MCODE_DECISION_ONCE;
            mcode_utf8_copy_trunc(fx->permission_id, sizeof(fx->permission_id),
                                  st->active_prompt.id, strlen(st->active_prompt.id));
            memset(&st->active_prompt, 0, sizeof(st->active_prompt));
            st->view = MCODE_VIEW_HOME;
            st->stats.approvals++;
            award_xp(st, 25U, now_ms, fx);
            if (fx->sfx == MCODE_SFX_NONE && st->settings.sound_enabled) {
                fx->sfx = MCODE_SFX_APPROVE;
            }
            fx->ui_dirty = true;
        } else if (key == MCODE_KEY_DOWN_CLICK) {
            mcode_utf8_copy_trunc(st->last_decided_prompt_id, sizeof(st->last_decided_prompt_id),
                                  st->active_prompt.id, strlen(st->active_prompt.id));
            fx->send_permission = true;
            fx->permission_decision = MCODE_DECISION_DENY;
            mcode_utf8_copy_trunc(fx->permission_id, sizeof(fx->permission_id),
                                  st->active_prompt.id, strlen(st->active_prompt.id));
            memset(&st->active_prompt, 0, sizeof(st->active_prompt));
            st->view = MCODE_VIEW_HOME;
            if (st->settings.sound_enabled) fx->sfx = MCODE_SFX_DENY;
            fx->ui_dirty = true;
        }
        return;
    }

    if (st->view == MCODE_VIEW_DETAIL) {
        const uint8_t total_pages = mcode_state_detail_total_pages(st);
        if (key == MCODE_KEY_UP_CLICK) {
            if (st->detail_page > 0U) { st->detail_page--; fx->ui_dirty = true; }
        } else if (key == MCODE_KEY_DOWN_CLICK) {
            if (st->detail_page + 1U < total_pages) { st->detail_page++; fx->ui_dirty = true; }
        } else if (key == MCODE_KEY_OK_CLICK || key == MCODE_KEY_MENU_LONG) {
            st->view = MCODE_VIEW_HOME;
            if (st->settings.sound_enabled) fx->sfx = MCODE_SFX_CLICK;
            fx->ui_dirty = true;
        }
        return;
    }

    if (st->view == MCODE_VIEW_SETTINGS) {
        if (key == MCODE_KEY_MENU_LONG || key == MCODE_KEY_OK_LONG) {
            st->view = MCODE_VIEW_HOME;
            if (st->settings.sound_enabled) fx->sfx = MCODE_SFX_CLICK;
            fx->ui_dirty = true;
            return;
        }
        if (key == MCODE_KEY_UP_CLICK) {
            if (st->settings_cursor > 0U) st->settings_cursor--;
            fx->ui_dirty = true;
        } else if (key == MCODE_KEY_DOWN_CLICK) {
            if (st->settings_cursor + 1U < (uint8_t)MCODE_SETTING_COUNT) st->settings_cursor++;
            fx->ui_dirty = true;
        } else if (key == MCODE_KEY_OK_CLICK) {
            switch ((mcode_setting_item_t)st->settings_cursor) {
            case MCODE_SETTING_LANGUAGE:
                st->settings.lang = (st->settings.lang == MCODE_LANG_ZH) ? MCODE_LANG_EN : MCODE_LANG_ZH;
                if (!st->has_live_heartbeat && st->message_count == 1U) set_welcome_bubble(st);
                fx->persist_settings = true;
                fx->send_status = true;
                break;
            case MCODE_SETTING_PERSONA:
                st->settings.persona = (mcode_persona_t)(((unsigned)st->settings.persona + 1U) %
                                                         (unsigned)MCODE_PERSONA_COUNT);
                st->transient_anim = MCODE_ANIM_HEART;
                st->transient_until_ms = now_ms + 2000ULL;
                fx->persist_settings = true;
                break;
            case MCODE_SETTING_AUTO_APPROVE:
                st->settings.auto_approve = !st->settings.auto_approve;
                fx->persist_settings = true;
                fx->send_status = true;
                break;
            case MCODE_SETTING_SOUND:
                st->settings.sound_enabled = !st->settings.sound_enabled;
                fx->persist_settings = true;
                break;
            case MCODE_SETTING_BRIGHTNESS:
                if (st->settings.brightness_pct >= 100U) st->settings.brightness_pct = 25U;
                else st->settings.brightness_pct = (uint8_t)(st->settings.brightness_pct + 25U);
                fx->update_backlight = true;
                fx->target_backlight_pct = st->settings.brightness_pct;
                fx->persist_settings = true;
                break;
            case MCODE_SETTING_BACK:
            default:
                st->view = MCODE_VIEW_HOME;
                break;
            }
            if (st->settings.sound_enabled) fx->sfx = MCODE_SFX_CLICK;
            fx->ui_dirty = true;
        }
        return;
    }

    // Home view: Companion Stage (cursor 0) + Speech Cards (cursor 1..message_count)
    if (key == MCODE_KEY_MENU_LONG) {
        st->view = MCODE_VIEW_SETTINGS;
        st->settings_cursor = 0U;
        if (st->settings.sound_enabled) fx->sfx = MCODE_SFX_CLICK;
        fx->ui_dirty = true;
        return;
    }
    if (key == MCODE_KEY_UP_CLICK) {
        if (st->home_cursor > 0U) { st->home_cursor--; fx->ui_dirty = true; }
        return;
    }
    if (key == MCODE_KEY_DOWN_CLICK) {
        if (st->home_cursor < (uint8_t)st->message_count) { st->home_cursor++; fx->ui_dirty = true; }
        return;
    }
    if (key == MCODE_KEY_OK_CLICK) {
        if (st->home_cursor == 0U) {
            st->view = MCODE_VIEW_SETTINGS;
            st->settings_cursor = 0U;
            if (st->settings.sound_enabled) fx->sfx = MCODE_SFX_CLICK;
        } else if (st->home_cursor <= (uint8_t)st->message_count) {
            const size_t midx = (size_t)(st->home_cursor - 1U);
            char probe[4][MCODE_DETAIL_LINE_BYTES];
            const size_t nlines = mcode_paginate_utf8(st->messages[midx].text, probe, 4U, 26U);
            if (nlines > 2U || st->is_streaming) {
                open_bubble_detail(st, midx);
                if (st->settings.sound_enabled) fx->sfx = MCODE_SFX_CLICK;
            } else {
                award_xp(st, 10U, now_ms, fx);
                if (fx->sfx == MCODE_SFX_NONE && st->settings.sound_enabled) {
                    fx->sfx = MCODE_SFX_APPROVE;
                }
            }
        }
        fx->ui_dirty = true;
        return;
    }
    if (key == MCODE_KEY_OK_LONG) {
        if (!st->ble_connected) {
            st->message_count = 1U;
            st->messages[0].role = MCODE_ROLE_ASSISTANT;
            (void)snprintf(st->messages[0].text, sizeof(st->messages[0].text), "%s",
                           st->settings.lang == MCODE_LANG_EN
                               ? "Not connected yet. Make sure mcode-buddy-bridge is running on your Mac."
                               : "尚未连上电脑桥接器，请确认电脑端 mcode-buddy-bridge 正在运行。");
            st->home_cursor = 1U;
            if (st->settings.sound_enabled) fx->sfx = MCODE_SFX_DENY;
            fx->ui_dirty = true;
            return;
        }
        st->view = MCODE_VIEW_RECORDING;
        st->mic_level_pct = 0U;
        st->record_elapsed_ms = 0U;
        fx->start_voice_record = true;
        fx->ui_dirty = true;
    }
}

void mcode_state_on_tick(mcode_app_state_t *st, uint64_t now_ms,
                         mcode_state_effects_t *fx)
{
    effects_clear(fx);
    if (!st) return;

    if (st->has_live_heartbeat &&
        now_ms >= st->last_heartbeat_ms &&
        (now_ms - st->last_heartbeat_ms) >= MCODE_HEARTBEAT_TIMEOUT_MS) {
        st->has_live_heartbeat = false;
        st->running_tasks = 0U;
        st->is_streaming = false;
        st->voice_sending = false;
        if (st->view == MCODE_VIEW_APPROVAL || st->view == MCODE_VIEW_QUESTION) {
            memset(&st->active_prompt, 0, sizeof(st->active_prompt));
            memset(&st->active_question, 0, sizeof(st->active_question));
            st->view = MCODE_VIEW_HOME;
        }
        fx->ui_dirty = true;
    }
}
