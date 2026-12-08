// main/mcode_buddy_ui.c
// Cyber-Deck Living Companion Stage + Level/XP + Streaming Speech Card + ask_user Card UI (240x320).
#include "mcode_buddy_ui.h"
#include "mcode_buddy_fonts.h"
#include "mcode_buddy_sprites.h"
#include "lvgl.h"
#include <stdio.h>
#include <string.h>

#define UI_BG_ROOT        0x080C15
#define UI_BG_CARD        0x111828
#define UI_BG_SPEECH_BOT  0x131D33
#define UI_BG_SPEECH_USR  0x142D47
#define UI_BG_ELEVATED    0x18233A
#define UI_BG_SELECTED    0x1F3156
#define UI_BORDER_SUBTLE  0x263658
#define UI_CYAN           0x00E5FF
#define UI_VIOLET         0x8B5CF6
#define UI_EMERALD        0x10E898
#define UI_AMBER          0xFFB020
#define UI_CORAL          0xFF5A5F
#define UI_PINK           0xFF6EB8
#define UI_TEXT_MAIN      0xF2F6FF
#define UI_TEXT_DIM       0x8E9FC2

#define SETTINGS_ROWS_VIS 5U

static uint16_t s_sprite_pixels[MCODE_SPRITE_W * MCODE_SPRITE_H];

static lv_obj_t *s_scr;
// Header Pill (x=24..216, y=10..34 -> w=192, h=24)
static lv_obj_t *s_hdr_bar;
static lv_obj_t *s_hdr_dot;
static lv_obj_t *s_hdr_title;
static lv_obj_t *s_hdr_mode;
static lv_obj_t *s_hdr_bat;

// Airy Bottom Pill (x=28..212, y=276..300 -> w=184, h=24, 20px above bottom bezel!)
static lv_obj_t *s_ftr_bar;
static lv_obj_t *s_ftr_label;

// 1. Cyber-Deck Home + Live Hold-to-Talk Stage (x=12..228, y=38..271 -> w=216, h=233)
static lv_obj_t *s_home_box;
static lv_obj_t *s_stage_card;       // y=0..140 (w=216, h=140)
static lv_obj_t *s_st_name_lvl_lbl;
static lv_obj_t *s_st_mood_lbl;
static lv_obj_t *s_st_canvas_frame;
static lv_obj_t *s_st_canvas;
static lv_obj_t *s_st_xp_track;
static lv_obj_t *s_st_xp_fill;

static lv_obj_t *s_speech_card;      // y=144..233 (w=216, h=89) - live streaming speech card!
static lv_obj_t *s_sp_who_lbl;
static lv_obj_t *s_sp_tag_lbl;
static lv_obj_t *s_sp_line0;
static lv_obj_t *s_sp_line1;

// 2. Full Detail Reader Card (x=12..228, y=38..271 -> w=216, h=233)
static lv_obj_t *s_detail_card;
static lv_obj_t *s_dt_who_lbl;
static lv_obj_t *s_dt_page_lbl;
static lv_obj_t *s_dt_lines[MCODE_DETAIL_LINES_PER_PAGE];

// 3. Settings Card (x=12..228, y=38..271 -> w=216, h=233)
static lv_obj_t *s_settings_card;
static lv_obj_t *s_cfg_title;
static lv_obj_t *s_cfg_rows[SETTINGS_ROWS_VIS];
static lv_obj_t *s_cfg_lbls[SETTINGS_ROWS_VIS];

// 4. ask_user Interactive Question Card (x=12..228, y=38..271 -> w=216, h=233)
static lv_obj_t *s_question_card;
static lv_obj_t *s_ask_title_lbl;
static lv_obj_t *s_ask_page_lbl;
static lv_obj_t *s_ask_q_box;
static lv_obj_t *s_ask_q_lines[MCODE_ASK_Q_LINES_PER_PAGE];
static lv_obj_t *s_ask_opt_rows[MCODE_ASK_MAX_OPTIONS];
static lv_obj_t *s_ask_opt_lbls[MCODE_ASK_MAX_OPTIONS];

// 5. Approval / Passkey Modal Card (x=12..228, y=38..271 -> w=216, h=233)
static lv_obj_t *s_modal_card;
static lv_obj_t *s_md_title_lbl;
static lv_obj_t *s_md_badge_lbl;
static lv_obj_t *s_md_body_lbl;
static lv_obj_t *s_md_state_lbl;

static void style_solid_box(lv_obj_t *obj, uint32_t bg_hex, uint32_t border_hex,
                            int border_w, int radius)
{
    lv_obj_remove_style_all(obj);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(obj, lv_color_hex(bg_hex), 0);
    lv_obj_set_style_radius(obj, radius, 0);
    lv_obj_set_style_border_width(obj, border_w, 0);
    if (border_w > 0) {
        lv_obj_set_style_border_color(obj, lv_color_hex(border_hex), 0);
    }
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
}

static lv_obj_t *make_single_line_label(lv_obj_t *parent, const lv_font_t *font,
                                        uint32_t color_hex, int x, int y, int w,
                                        lv_label_long_mode_t long_mode)
{
    lv_obj_t *lbl = lv_label_create(parent);
    lv_obj_remove_style_all(lbl);
    lv_obj_set_style_text_font(lbl, font, 0);
    lv_obj_set_style_text_color(lbl, lv_color_hex(color_hex), 0);
    lv_obj_set_style_pad_all(lbl, 0, 0);
    lv_obj_set_pos(lbl, x, y);
    const int32_t lh = lv_font_get_line_height(font);
    lv_obj_set_size(lbl, w, lh);
    lv_label_set_long_mode(lbl, long_mode);
    return lbl;
}

static void set_visible(lv_obj_t *obj, bool vis)
{
    if (vis) lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
}

void mcode_ui_init(const mcode_app_state_t *initial_state, uint64_t now_ms)
{
    s_scr = lv_obj_create(NULL);
    style_solid_box(s_scr, UI_BG_ROOT, 0, 0, 0);

    // Header Pill: x=16..224, y=10..34 (w=208, h=24 -> inner 206x22, >8px inside R=30 arc)
    s_hdr_bar = lv_obj_create(s_scr);
    style_solid_box(s_hdr_bar, UI_BG_ELEVATED, UI_BORDER_SUBTLE, 1, 11);
    lv_obj_set_pos(s_hdr_bar, 16, 10);
    lv_obj_set_size(s_hdr_bar, 208, 24);

    s_hdr_dot = lv_obj_create(s_hdr_bar);
    style_solid_box(s_hdr_dot, UI_TEXT_DIM, 0, 0, 4);
    lv_obj_set_pos(s_hdr_dot, 7, 7);
    lv_obj_set_size(s_hdr_dot, 8, 8);

    s_hdr_title = make_single_line_label(s_hdr_bar, &mcode_font_14, UI_TEXT_MAIN,
                                         18, 0, 100, LV_LABEL_LONG_CLIP);
    s_hdr_mode  = make_single_line_label(s_hdr_bar, &mcode_font_14, UI_EMERALD,
                                         120, 0, 38, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(s_hdr_mode, LV_TEXT_ALIGN_CENTER, 0);
    s_hdr_bat   = make_single_line_label(s_hdr_bar, &mcode_font_14, UI_EMERALD,
                                         160, 0, 42, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(s_hdr_bat, LV_TEXT_ALIGN_RIGHT, 0);

    // Airy Bottom Pill: x=28..212, y=276..300 (w=184, h=24 -> inner 182x22)
    s_ftr_bar = lv_obj_create(s_scr);
    style_solid_box(s_ftr_bar, UI_BG_ELEVATED, UI_BORDER_SUBTLE, 1, 11);
    lv_obj_set_pos(s_ftr_bar, 28, 276);
    lv_obj_set_size(s_ftr_bar, 184, 24);
    s_ftr_label = make_single_line_label(s_ftr_bar, &mcode_font_14, UI_CYAN,
                                         4, 0, 174, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(s_ftr_label, LV_TEXT_ALIGN_CENTER, 0);

    // 1. Cyber-Deck Home Box (x=12..228, y=38..271 -> w=216, h=233)
    s_home_box = lv_obj_create(s_scr);
    style_solid_box(s_home_box, UI_BG_ROOT, 0, 0, 0);
    lv_obj_set_pos(s_home_box, 12, 38);
    lv_obj_set_size(s_home_box, 216, 233);

    // Giant Hero Companion Stage Card: y=0..140 (w=216, h=140 -> inner 214x138)
    s_stage_card = lv_obj_create(s_home_box);
    style_solid_box(s_stage_card, UI_BG_CARD, UI_BORDER_SUBTLE, 1, 14);
    lv_obj_set_pos(s_stage_card, 0, 0);
    lv_obj_set_size(s_stage_card, 216, 140);

    s_st_name_lvl_lbl = make_single_line_label(s_stage_card, &mcode_font_14, UI_CYAN,
                                               10, 3, 108, LV_LABEL_LONG_CLIP);
    s_st_mood_lbl = make_single_line_label(s_stage_card, &mcode_font_14, UI_VIOLET,
                                           120, 3, 84, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(s_st_mood_lbl, LV_TEXT_ALIGN_RIGHT, 0);

    s_st_canvas_frame = lv_obj_create(s_stage_card);
    style_solid_box(s_st_canvas_frame, 0x0B101E, UI_BORDER_SUBTLE, 1, 10);
    lv_obj_set_pos(s_st_canvas_frame, 34, 26);
    lv_obj_set_size(s_st_canvas_frame, 146, 98);

    s_st_canvas = lv_canvas_create(s_st_canvas_frame);
    lv_canvas_set_buffer(s_st_canvas, s_sprite_pixels,
                         MCODE_SPRITE_W, MCODE_SPRITE_H, LV_COLOR_FORMAT_RGB565);
    lv_obj_set_pos(s_st_canvas, 0, 0);

    s_st_xp_track = lv_obj_create(s_stage_card);
    style_solid_box(s_st_xp_track, 0x090D16, UI_BORDER_SUBTLE, 1, 3);
    lv_obj_set_pos(s_st_xp_track, 12, 128);
    lv_obj_set_size(s_st_xp_track, 190, 6);

    s_st_xp_fill = lv_obj_create(s_st_xp_track);
    style_solid_box(s_st_xp_fill, UI_CYAN, 0, 0, 2);
    lv_obj_set_pos(s_st_xp_fill, 0, 0);
    lv_obj_set_size(s_st_xp_fill, 18, 4);

    // Single Sleek Streaming Speech Card Below Stage: y=144..233 (w=216, h=89 -> inner 212x85)
    s_speech_card = lv_obj_create(s_home_box);
    style_solid_box(s_speech_card, UI_BG_SPEECH_BOT, UI_CYAN, 1, 14);
    lv_obj_set_pos(s_speech_card, 0, 144);
    lv_obj_set_size(s_speech_card, 216, 89);

    s_sp_who_lbl = make_single_line_label(s_speech_card, &mcode_font_14, UI_EMERALD,
                                          10, 3, 128, LV_LABEL_LONG_CLIP);
    s_sp_tag_lbl = make_single_line_label(s_speech_card, &mcode_font_14, UI_CYAN,
                                          140, 3, 62, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(s_sp_tag_lbl, LV_TEXT_ALIGN_RIGHT, 0);

    s_sp_line0 = make_single_line_label(s_speech_card, &mcode_font_14, UI_TEXT_MAIN,
                                        10, 29, 192, LV_LABEL_LONG_CLIP);
    s_sp_line1 = make_single_line_label(s_speech_card, &mcode_font_14, UI_TEXT_MAIN,
                                        10, 56, 192, LV_LABEL_LONG_DOT);

    // 2. Full Detail Reader Card (x=12..228, y=38..271 -> w=216, h=233)
    s_detail_card = lv_obj_create(s_scr);
    style_solid_box(s_detail_card, UI_BG_CARD, UI_CYAN, 1, 14);
    lv_obj_set_pos(s_detail_card, 12, 38);
    lv_obj_set_size(s_detail_card, 216, 233);

    s_dt_who_lbl  = make_single_line_label(s_detail_card, &mcode_font_14, UI_CYAN,
                                           10, 5, 140, LV_LABEL_LONG_CLIP);
    s_dt_page_lbl = make_single_line_label(s_detail_card, &mcode_font_14, UI_TEXT_DIM,
                                           152, 5, 52, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(s_dt_page_lbl, LV_TEXT_ALIGN_RIGHT, 0);

    for (size_t i = 0U; i < MCODE_DETAIL_LINES_PER_PAGE; ++i) {
        s_dt_lines[i] = make_single_line_label(s_detail_card, &mcode_font_14, UI_TEXT_MAIN,
                                               10, 34 + (int)i * 32, 194, LV_LABEL_LONG_CLIP);
    }

    // 3. Settings Card (x=12..228, y=38..271 -> w=216, h=233)
    s_settings_card = lv_obj_create(s_scr);
    style_solid_box(s_settings_card, UI_BG_CARD, UI_BORDER_SUBTLE, 1, 14);
    lv_obj_set_pos(s_settings_card, 12, 38);
    lv_obj_set_size(s_settings_card, 216, 233);

    s_cfg_title = make_single_line_label(s_settings_card, &mcode_font_18, UI_CYAN,
                                         10, 6, 194, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(s_cfg_title, LV_TEXT_ALIGN_CENTER, 0);

    for (size_t i = 0U; i < SETTINGS_ROWS_VIS; ++i) {
        s_cfg_rows[i] = lv_obj_create(s_settings_card);
        style_solid_box(s_cfg_rows[i], UI_BG_ELEVATED, UI_BORDER_SUBTLE, 1, 8);
        lv_obj_set_pos(s_cfg_rows[i], 8, 39 + (int)i * 38);
        lv_obj_set_size(s_cfg_rows[i], 198, 33);
        s_cfg_lbls[i] = make_single_line_label(s_cfg_rows[i], &mcode_font_14, UI_TEXT_MAIN,
                                               8, 4, 180, LV_LABEL_LONG_DOT);
    }

    // 4. ask_user Interactive Question Card (x=12..228, y=38..271 -> w=216, h=233, inner 212x229)
    s_question_card = lv_obj_create(s_scr);
    style_solid_box(s_question_card, UI_BG_CARD, UI_AMBER, 2, 14);
    lv_obj_set_pos(s_question_card, 12, 38);
    lv_obj_set_size(s_question_card, 216, 233);

    s_ask_title_lbl = make_single_line_label(s_question_card, &mcode_font_14, UI_AMBER,
                                             10, 3, 134, LV_LABEL_LONG_DOT);
    s_ask_page_lbl  = make_single_line_label(s_question_card, &mcode_font_14, UI_CYAN,
                                             148, 3, 54, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(s_ask_page_lbl, LV_TEXT_ALIGN_RIGHT, 0);

    s_ask_q_box = lv_obj_create(s_question_card);
    style_solid_box(s_ask_q_box, 0x0B101E, UI_BORDER_SUBTLE, 1, 8);
    lv_obj_set_pos(s_ask_q_box, 8, 27);
    lv_obj_set_size(s_ask_q_box, 196, 74);

    for (size_t i = 0U; i < MCODE_ASK_Q_LINES_PER_PAGE; ++i) {
        s_ask_q_lines[i] = make_single_line_label(s_ask_q_box, &mcode_font_14, UI_TEXT_MAIN,
                                                  7, 2 + (int)i * 23, 180, LV_LABEL_LONG_CLIP);
    }

    for (size_t i = 0U; i < MCODE_ASK_MAX_OPTIONS; ++i) {
        s_ask_opt_rows[i] = lv_obj_create(s_question_card);
        style_solid_box(s_ask_opt_rows[i], UI_BG_ELEVATED, UI_BORDER_SUBTLE, 1, 8);
        lv_obj_set_pos(s_ask_opt_rows[i], 8, 105 + (int)i * 31);
        lv_obj_set_size(s_ask_opt_rows[i], 196, 28);
        s_ask_opt_lbls[i] = make_single_line_label(s_ask_opt_rows[i], &mcode_font_14, UI_TEXT_MAIN,
                                                   7, 2, 180, LV_LABEL_LONG_DOT);
    }

    // 5. Approval / Passkey Modal Card (x=12..228, y=38..271 -> w=216, h=233)
    s_modal_card = lv_obj_create(s_scr);
    style_solid_box(s_modal_card, UI_BG_CARD, UI_AMBER, 2, 14);
    lv_obj_set_pos(s_modal_card, 12, 38);
    lv_obj_set_size(s_modal_card, 216, 233);

    s_md_title_lbl = make_single_line_label(s_modal_card, &mcode_font_18, UI_AMBER,
                                            10, 6, 192, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(s_md_title_lbl, LV_TEXT_ALIGN_CENTER, 0);

    s_md_badge_lbl = make_single_line_label(s_modal_card, &mcode_font_14, UI_CYAN,
                                            12, 37, 188, LV_LABEL_LONG_DOT);

    lv_obj_t *md_box = lv_obj_create(s_modal_card);
    style_solid_box(md_box, 0x0B0F1A, UI_BORDER_SUBTLE, 1, 8);
    lv_obj_set_pos(md_box, 10, 63);
    lv_obj_set_size(md_box, 192, 129);

    s_md_body_lbl = lv_label_create(md_box);
    lv_obj_remove_style_all(s_md_body_lbl);
    lv_obj_set_style_text_font(s_md_body_lbl, &mcode_font_14, 0);
    lv_obj_set_style_text_color(s_md_body_lbl, lv_color_hex(UI_TEXT_MAIN), 0);
    lv_obj_set_style_text_line_space(s_md_body_lbl, 2, 0);
    lv_obj_set_style_pad_all(s_md_body_lbl, 0, 0);
    lv_obj_set_pos(s_md_body_lbl, 8, 5);
    lv_obj_set_size(s_md_body_lbl, 174, 117);
    lv_label_set_long_mode(s_md_body_lbl, LV_LABEL_LONG_DOT);

    s_md_state_lbl = make_single_line_label(s_modal_card, &mcode_font_14, UI_AMBER,
                                            10, 199, 192, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(s_md_state_lbl, LV_TEXT_ALIGN_CENTER, 0);

    lv_screen_load(s_scr);
    mcode_ui_render(initial_state, 0U, now_ms);
}

static void fmt_setting_row(char *buf, size_t cap, const mcode_app_state_t *st, uint8_t idx)
{
    const bool en = (st->settings.lang == MCODE_LANG_EN);
    switch ((mcode_setting_item_t)idx) {
    case MCODE_SETTING_LANGUAGE:
        (void)snprintf(buf, cap, "%s", en ? "Language: English" : "界面语言: 中文");
        break;
    case MCODE_SETTING_PERSONA:
        (void)snprintf(buf, cap, en ? "Buddy: %s" : "切换角色: %s",
                       mcode_persona_name(st->settings.persona, st->settings.lang));
        break;
    case MCODE_SETTING_AUTO_APPROVE:
        if (en) (void)snprintf(buf, cap, "Approval: %s", st->settings.auto_approve ? "Always" : "Ask");
        else    (void)snprintf(buf, cap, "权限审批: %s", st->settings.auto_approve ? "始终允许" : "手动确认");
        break;
    case MCODE_SETTING_SOUND:
        if (en) (void)snprintf(buf, cap, "Sound: %s", st->settings.sound_enabled ? "On" : "Mute");
        else    (void)snprintf(buf, cap, "提示音效: %s", st->settings.sound_enabled ? "开启" : "静音");
        break;
    case MCODE_SETTING_BRIGHTNESS:
        (void)snprintf(buf, cap, en ? "Brightness: %u%%" : "屏幕亮度: %u%%",
                       (unsigned)st->settings.brightness_pct);
        break;
    case MCODE_SETTING_BACK:
    default:
        (void)snprintf(buf, cap, "%s", en ? "Back" : "返回舞台");
        break;
    }
}

void mcode_ui_render(const mcode_app_state_t *st, uint32_t anim_frame, uint64_t now_ms)
{
    if (!st || !s_scr) return;
    const bool en = (st->settings.lang == MCODE_LANG_EN);
    const mcode_anim_state_t anim = mcode_state_active_anim(st, now_ms);
    const bool busy = st->voice_sending || st->is_streaming || (st->running_tasks > 0U);

    // 1. Header Pill
    uint32_t dot_col = UI_TEXT_DIM;
    if (anim == MCODE_ANIM_ATTENTION) dot_col = (anim_frame % 2U == 0U) ? UI_AMBER : UI_CORAL;
    else if (anim == MCODE_ANIM_LISTENING) dot_col = (anim_frame % 2U == 0U) ? UI_EMERALD : UI_CYAN;
    else if (st->ble_connected && st->has_live_heartbeat) dot_col = busy ? UI_CYAN : UI_EMERALD;
    else if (st->ble_connected) dot_col = UI_CYAN;
    lv_obj_set_style_bg_color(s_hdr_dot, lv_color_hex(dot_col), 0);

    if (st->view == MCODE_VIEW_QUESTION) {
        lv_label_set_text(s_hdr_title, en ? "Bunny Asks" : "Bunny 提问");
    } else if (st->ble_connected && st->has_live_heartbeat) {
        if (st->is_streaming) {
            lv_label_set_text(s_hdr_title, en ? "Streaming" : "流式输出中");
        } else if (en) {
            lv_label_set_text(s_hdr_title, busy ? "Bunny Busy" : "Bunny Live");
        } else {
            lv_label_set_text(s_hdr_title, busy ? "Bunny 思考中" : "Bunny 在线");
        }
    } else {
        lv_label_set_text(s_hdr_title, en ? "Offline" : "Bunny 离线");
    }

    lv_obj_set_style_text_color(
        s_hdr_mode, lv_color_hex(st->settings.auto_approve ? UI_EMERALD : UI_AMBER), 0);
    if (en) lv_label_set_text(s_hdr_mode, st->settings.auto_approve ? "Auto" : "Ask");
    else    lv_label_set_text(s_hdr_mode, st->settings.auto_approve ? "常允" : "手动");

    if (st->battery_soc >= 0 && st->battery_soc <= 100) {
        const uint32_t bat_col = (st->battery_soc >= 50) ? UI_EMERALD
                               : (st->battery_soc >= 20) ? UI_AMBER
                                                         : UI_CORAL;
        lv_obj_set_style_text_color(s_hdr_bat, lv_color_hex(bat_col), 0);
        lv_label_set_text_fmt(s_hdr_bat, "%d%%", st->battery_soc);
    } else {
        lv_obj_set_style_text_color(s_hdr_bat, lv_color_hex(UI_TEXT_DIM), 0);
        lv_label_set_text(s_hdr_bat, "--");
    }

    // 2. View visibility
    const bool show_stage = (st->view == MCODE_VIEW_HOME || st->view == MCODE_VIEW_RECORDING);
    set_visible(s_home_box,      show_stage);
    set_visible(s_detail_card,   st->view == MCODE_VIEW_DETAIL);
    set_visible(s_settings_card, st->view == MCODE_VIEW_SETTINGS);
    set_visible(s_question_card, st->view == MCODE_VIEW_QUESTION);
    set_visible(s_modal_card,    st->view == MCODE_VIEW_APPROVAL || st->view == MCODE_VIEW_PASSKEY);

    if (show_stage) {
        mcode_sprite_render(s_sprite_pixels, st->settings.persona, anim,
                            anim_frame, st->mic_level_pct);
        lv_obj_invalidate(s_st_canvas);

        const bool stage_focused = (st->view == MCODE_VIEW_HOME && st->home_cursor == 0U);
        uint32_t stage_border = stage_focused ? UI_CYAN
                              : (anim == MCODE_ANIM_LISTENING) ? UI_EMERALD
                              : (anim == MCODE_ANIM_CELEBRATE) ? UI_AMBER
                                                               : UI_BORDER_SUBTLE;
        lv_obj_set_style_border_width(s_stage_card, (stage_focused || anim == MCODE_ANIM_LISTENING) ? 2 : 1, 0);
        lv_obj_set_style_border_color(s_stage_card, lv_color_hex(stage_border), 0);

        lv_label_set_text_fmt(s_st_name_lvl_lbl, "%s · Lv.%u",
                              mcode_persona_name(st->settings.persona, st->settings.lang),
                              (unsigned)st->stats.level);

        if (anim == MCODE_ANIM_LISTENING) {
            const uint32_t tenths = st->record_elapsed_ms / 100U;
            lv_obj_set_style_text_color(s_st_mood_lbl, lv_color_hex(UI_EMERALD), 0);
            lv_label_set_text_fmt(s_st_mood_lbl, "REC %u.%us",
                                  (unsigned)(tenths / 10U), (unsigned)(tenths % 10U));
        } else if (anim == MCODE_ANIM_CELEBRATE) {
            lv_obj_set_style_text_color(s_st_mood_lbl, lv_color_hex(UI_AMBER), 0);
            lv_label_set_text(s_st_mood_lbl, en ? "LEVEL UP!" : "升级啦!!");
        } else if (stage_focused) {
            lv_obj_set_style_text_color(s_st_mood_lbl, lv_color_hex(UI_CYAN), 0);
            lv_label_set_text(s_st_mood_lbl, en ? "● Settings" : "● 打开设置");
        } else {
            lv_obj_set_style_text_color(s_st_mood_lbl, lv_color_hex(UI_VIOLET), 0);
            lv_label_set_text(s_st_mood_lbl, mcode_rank_title(st->stats.level, st->settings.lang));
        }

        const uint32_t permille = mcode_xp_progress_permille(st->stats.total_xp);
        int xp_w = (int)((188U * permille) / 1000U);
        if (xp_w < 8) xp_w = 8;
        lv_obj_set_width(s_st_xp_fill, xp_w);

        if (st->view == MCODE_VIEW_RECORDING) {
            lv_obj_set_style_bg_color(s_speech_card, lv_color_hex(UI_BG_SPEECH_BOT), 0);
            lv_obj_set_style_border_width(s_speech_card, 2, 0);
            lv_obj_set_style_border_color(s_speech_card, lv_color_hex(UI_EMERALD), 0);
            lv_obj_set_style_text_color(s_sp_who_lbl, lv_color_hex(UI_EMERALD), 0);
            lv_label_set_text(s_sp_who_lbl, en ? "Direct Audio..." : "语音直传录音中...");
            lv_label_set_text(s_sp_tag_lbl, en ? "Max 8s" : "最长 8秒");
            lv_label_set_text(s_sp_line0, en ? "Speak to the mic now," : "直接对着设备说话，");
            lv_label_set_text(s_sp_line1, en ? "release ● to send audio." : "松开确定键直传原声给 Bunny。");
            lv_label_set_text(s_ftr_label, en ? "Up●Send   ▼Cancel" : "松开●发送   ▼取消");
            return;
        }

        const size_t idx = (st->home_cursor > 0U && st->home_cursor <= st->message_count)
                               ? (size_t)(st->home_cursor - 1U)
                               : (st->message_count > 0U ? (st->message_count - 1U) : 0U);
        const mcode_chat_msg_t *m = &st->messages[idx];
        const bool is_usr = (m->role == MCODE_ROLE_USER);
        const bool is_latest = (idx + 1U == st->message_count);
        const bool card_focused = (st->home_cursor > 0U);
        const bool live_stream_card = (!is_usr && is_latest && st->is_streaming);

        lv_obj_set_style_bg_color(
            s_speech_card, lv_color_hex(is_usr ? UI_BG_SPEECH_USR : UI_BG_SPEECH_BOT), 0);
        lv_obj_set_style_border_width(s_speech_card, (card_focused || live_stream_card) ? 2 : 1, 0);
        const uint32_t sp_border = live_stream_card
                                       ? ((anim_frame % 2U == 0U) ? UI_EMERALD : UI_CYAN)
                                       : (card_focused ? UI_CYAN : UI_BORDER_SUBTLE);
        lv_obj_set_style_border_color(s_speech_card, lv_color_hex(sp_border), 0);

        lv_obj_set_style_text_color(
            s_sp_who_lbl, lv_color_hex(is_usr ? UI_CYAN : UI_EMERALD), 0);
        if (live_stream_card) {
            lv_label_set_text(s_sp_who_lbl, en ? "Bunny typing..." : "Bunny 输出中...");
        } else if (st->voice_sending && is_latest) {
            lv_label_set_text(s_sp_who_lbl, en ? "Bunny listening..." : "Bunny 听音中...");
        } else {
            lv_label_set_text(s_sp_who_lbl,
                              is_usr ? (en ? "You said" : "你刚说")
                                     : "Bunny");
        }

        // During live streaming, show the latest tail 2 lines from full_reply (static buffer keeps task stack lean!)
        static char all_lines[MCODE_DETAIL_MAX_LINES][MCODE_DETAIL_LINE_BYTES];
        const char *card_txt = (!is_usr && is_latest && st->full_reply[0] != '\0')
                                   ? st->full_reply
                                   : m->text;
        const size_t nlines = mcode_paginate_utf8(card_txt, all_lines, MCODE_DETAIL_MAX_LINES, 26U);
        if (live_stream_card && nlines > 2U) {
            lv_label_set_text(s_sp_tag_lbl, en ? "● Live" : "● 实时");
            lv_label_set_text(s_sp_line0, all_lines[nlines - 2U]);
            lv_label_set_text(s_sp_line1, all_lines[nlines - 1U]);
        } else {
            if (nlines > 2U) {
                lv_label_set_text(s_sp_tag_lbl, en ? "● Full" : "● 全文");
            } else if (st->message_count > 1U) {
                lv_label_set_text_fmt(s_sp_tag_lbl, "%u/%u",
                                      (unsigned)(idx + 1U), (unsigned)st->message_count);
            } else {
                lv_label_set_text(s_sp_tag_lbl, "");
            }

            lv_label_set_text(s_sp_line0, nlines >= 1U ? all_lines[0] : "");
            if (nlines > 2U) {
                char l2_ellipsis[MCODE_DETAIL_LINE_BYTES + 4U];
                (void)snprintf(l2_ellipsis, sizeof(l2_ellipsis), "%s...", all_lines[1]);
                lv_label_set_text(s_sp_line1, l2_ellipsis);
            } else {
                lv_label_set_text(s_sp_line1, nlines >= 2U ? all_lines[1] : "");
            }
        }

        lv_label_set_text(s_ftr_label,
                          en ? "●Read   Hold ● Talk"
                             : "●详情   按住●对讲");
        return;
    }

    if (st->view == MCODE_VIEW_QUESTION) {
        const uint8_t qpages = mcode_state_ask_q_total_pages(st);
        const char *title = (st->active_question.title[0] != '\0')
                                ? st->active_question.title
                                : (en ? "Please Choose" : "请你确认选择");
        lv_label_set_text(s_ask_title_lbl, title);
        if (qpages > 1U) {
            lv_label_set_text_fmt(s_ask_page_lbl, "%u/%u",
                                  (unsigned)(st->ask_q_page + 1U), (unsigned)qpages);
        } else {
            lv_label_set_text_fmt(s_ask_page_lbl, "%u/%u",
                                  (unsigned)(st->ask_cursor + 1U),
                                  (unsigned)(st->active_question.option_count > 0U
                                                 ? st->active_question.option_count
                                                 : 1U));
        }

        const size_t qbase = (size_t)st->ask_q_page * MCODE_ASK_Q_LINES_PER_PAGE;
        for (size_t i = 0U; i < MCODE_ASK_Q_LINES_PER_PAGE; ++i) {
            lv_label_set_text(s_ask_q_lines[i],
                              (qbase + i < st->ask_q_line_count)
                                  ? st->ask_q_lines[qbase + i]
                                  : "");
        }

        for (size_t i = 0U; i < MCODE_ASK_MAX_OPTIONS; ++i) {
            const bool vis = (i < st->active_question.option_count);
            set_visible(s_ask_opt_rows[i], vis);
            if (!vis) continue;
            const bool sel = ((uint8_t)i == st->ask_cursor);
            lv_obj_set_style_bg_color(s_ask_opt_rows[i],
                                      lv_color_hex(sel ? UI_BG_SELECTED : UI_BG_ELEVATED), 0);
            lv_obj_set_style_border_color(s_ask_opt_rows[i],
                                          lv_color_hex(sel ? UI_CYAN : UI_BORDER_SUBTLE), 0);
            lv_obj_set_style_text_color(s_ask_opt_lbls[i],
                                        lv_color_hex(sel ? UI_CYAN : UI_TEXT_MAIN), 0);
            lv_label_set_text_fmt(s_ask_opt_lbls[i], "%s%u. %s",
                                  sel ? "▸ " : "  ",
                                  (unsigned)(i + 1U),
                                  st->active_question.options[i].label);
        }

        if (qpages > 1U) {
            lv_label_set_text(s_ftr_label,
                              en ? "▲▼Opt ●OK Hold●Pg"
                                 : "▲▼选 ●确认 长按●翻页");
        } else {
            lv_label_set_text(s_ftr_label,
                              en ? "▲▼Opt ●OK Hold▲No"
                                 : "▲▼选 ●确认 长按▲取消");
        }
        return;
    }

    if (st->view == MCODE_VIEW_DETAIL) {
        const bool is_usr = (st->detail_role == MCODE_ROLE_USER);
        if (!is_usr && st->is_streaming) {
            lv_label_set_text(s_dt_who_lbl, en ? "Bunny Streaming..." : "Bunny 实时输出...");
        } else {
            lv_label_set_text(s_dt_who_lbl,
                              is_usr ? (en ? "Your Voice" : "你的发言")
                                     : (en ? "Bunny Reply" : "Bunny 回复"));
        }
        lv_label_set_text_fmt(s_dt_page_lbl, "%u/%u",
                              (unsigned)(st->detail_page + 1U),
                              (unsigned)mcode_state_detail_total_pages(st));

        const size_t base = (size_t)st->detail_page * MCODE_DETAIL_LINES_PER_PAGE;
        for (size_t i = 0U; i < MCODE_DETAIL_LINES_PER_PAGE; ++i) {
            lv_label_set_text(s_dt_lines[i],
                              (base + i < st->detail_line_count) ? st->detail_lines[base + i] : "");
        }
        lv_label_set_text(s_ftr_label, en ? "▲▼Scroll   ●Back" : "▲▼翻页   ●返回");
        return;
    }

    if (st->view == MCODE_VIEW_SETTINGS) {
        lv_label_set_text_fmt(s_cfg_title, en ? "Settings (%u/%u)" : "设置 (%u/%u)",
                              (unsigned)(st->settings_cursor + 1U),
                              (unsigned)MCODE_SETTING_COUNT);
        uint8_t win_start = 0U;
        if (st->settings_cursor >= SETTINGS_ROWS_VIS) {
            win_start = (uint8_t)(st->settings_cursor - SETTINGS_ROWS_VIS + 1U);
        }
        char row_buf[64];
        for (size_t i = 0U; i < SETTINGS_ROWS_VIS; ++i) {
            const uint8_t idx = (uint8_t)(win_start + i);
            const bool sel = (idx == st->settings_cursor);
            fmt_setting_row(row_buf, sizeof(row_buf), st, idx);
            lv_obj_set_style_bg_color(s_cfg_rows[i],
                                      lv_color_hex(sel ? UI_BG_SELECTED : UI_BG_ELEVATED), 0);
            lv_obj_set_style_border_color(s_cfg_rows[i],
                                          lv_color_hex(sel ? UI_CYAN : UI_BORDER_SUBTLE), 0);
            lv_obj_set_style_text_color(s_cfg_lbls[i],
                                        lv_color_hex(sel ? UI_CYAN : UI_TEXT_MAIN), 0);
            lv_label_set_text_fmt(s_cfg_lbls[i], "%s%s", sel ? "▸ " : "  ", row_buf);
        }
        lv_label_set_text(s_ftr_label, en ? "▲▼Select   ●Toggle" : "▲▼选择   ●切换/返回");
        return;
    }

    if (st->view == MCODE_VIEW_APPROVAL) {
        lv_obj_set_style_border_color(s_modal_card, lv_color_hex(UI_AMBER), 0);
        lv_obj_set_style_text_color(s_md_title_lbl, lv_color_hex(UI_AMBER), 0);
        lv_label_set_text(s_md_title_lbl, en ? "Approval Needed" : "需要你确认");
        lv_label_set_text_fmt(s_md_badge_lbl, en ? "Tool: %s" : "操作: %s",
                              st->active_prompt.tool);

        const char *hint = st->active_prompt.hint[0] != '\0'
                               ? st->active_prompt.hint
                               : (en ? "(No extra args)" : "(无附加参数)");
        const size_t hlen = strlen(hint);
        size_t offset = (size_t)st->prompt_hint_scroll * 42U;
        if (offset >= hlen) offset = 0U;
        while (offset < hlen && (((uint8_t)hint[offset] & 0xC0U) == 0x80U)) offset++;
        lv_label_set_text(s_md_body_lbl, hint + offset);
        lv_label_set_text(s_md_state_lbl,
                          en ? "Hold ● for Always-Allow" : "长按 ● 开启始终允许");
        lv_label_set_text(s_ftr_label,
                          en ? "▼No ●OK Hold:Auto"
                             : "▼拒绝  ●同意  长按常允");
        return;
    }

    lv_obj_set_style_border_color(s_modal_card, lv_color_hex(UI_CYAN), 0);
    lv_obj_set_style_text_color(s_md_title_lbl, lv_color_hex(UI_CYAN), 0);
    lv_label_set_text(s_md_title_lbl, en ? "BLE Passkey" : "蓝牙配对码");
    lv_label_set_text_fmt(s_md_badge_lbl, "ID: %s", st->adv_name);
    lv_label_set_text_fmt(s_md_body_lbl,
                          en ? "Enter on computer:\n\n   %06u" : "请在电脑输入:\n\n   %06u",
                          (unsigned)st->passkey_code);
    lv_label_set_text(s_md_state_lbl, en ? "Auto-reconnects after" : "配对后自动重连");
    lv_label_set_text(s_ftr_label, en ? "▼Close" : "▼关闭");
}
