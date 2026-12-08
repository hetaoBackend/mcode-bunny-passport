// tests/test_mcode_buddy.c
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "mcode_buddy_adpcm.h"
#include "mcode_buddy_line.h"
#include "mcode_buddy_protocol.h"
#include "mcode_buddy_sprites.h"
#include "mcode_buddy_state.h"

static void test_adpcm_and_voice_packets(void)
{
    int16_t src_pcm[256];
    uint8_t adpcm[128];
    int16_t dec_pcm[256];
    for (int i = 0; i < 256; ++i) {
        src_pcm[i] = (int16_t)((i % 32 < 16) ? (i * 60) : -(i * 60));
    }
    mcode_adpcm_state_t enc, dec;
    mcode_adpcm_init(&enc);
    mcode_adpcm_init(&dec);
    assert(mcode_adpcm_encode(&enc, src_pcm, 256U, adpcm) == 128U);
    assert(mcode_adpcm_decode(&dec, adpcm, 128U, dec_pcm) == 256U);

    char line[320];
    int n = mcode_protocol_format_voice_chunk(line, sizeof(line), 3U, adpcm, 120U);
    assert(n > 160 && n < 240);
}

static void test_streaming_speech_and_detail_autofollow(void)
{
    mcode_app_state_t st;
    mcode_state_effects_t fx;
    mcode_state_init(&st, NULL, NULL, 1000ULL);
    mcode_state_on_ble_connected(&st, 1200ULL, &fx);
    assert(st.stats.level == 1U);

    // Hold OK -> live LISTENING anim on stage; Release OK -> sends voice + awards 35 XP!
    mcode_state_on_key(&st, MCODE_KEY_OK_LONG, 2000ULL, &fx);
    assert(st.view == MCODE_VIEW_RECORDING);
    assert(mcode_state_active_anim(&st, 2100ULL) == MCODE_ANIM_LISTENING);
    mcode_state_on_key(&st, MCODE_KEY_OK_RELEASE, 3200ULL, &fx);
    assert(st.view == MCODE_VIEW_HOME);
    assert(fx.stop_and_send_voice);
    assert(st.stats.total_xp == 35U);

    // Stream chunk 1: streaming=true -> updates speech card immediately WITHOUT premature XP spam
    mcode_wire_event_t ev;
    const char *s1 =
        "{\"running\":1,\"streaming\":true,\"messages\":["
        "{\"role\":\"user\",\"text\":\"● [AI Passport 语音直传]\"},"
        "{\"role\":\"assistant\",\"text\":\"好的，我正在帮你查询小宸的飞书...\"}]}";
    assert(mcode_protocol_parse_line(s1, strlen(s1), &ev) == MCODE_PROTO_OK);
    assert(ev.heartbeat.streaming == true);
    mcode_state_on_wire_event(&st, &ev, 3400ULL, &fx);
    assert(st.is_streaming == true);
    assert(mcode_state_active_anim(&st, 3450ULL) == MCODE_ANIM_BUSY);
    assert(st.stats.total_xp == 35U); // XP held until streaming completes!

    // User opens Detail Reader mid-stream -> detail view auto-refreshes as more tokens arrive!
    mcode_state_on_key(&st, MCODE_KEY_OK_CLICK, 3500ULL, &fx);
    assert(st.view == MCODE_VIEW_DETAIL);

    const char *s2 =
        "{\"running\":0,\"streaming\":false,\"messages\":["
        "{\"role\":\"user\",\"text\":\"● [AI Passport 语音直传]\"},"
        "{\"role\":\"assistant\",\"text\":\"好的，已经找到小宸的飞书账号！今天上海晴朗微风，我已经准备好发送内容，接下来请你在屏幕卡片上确认发送。\"}]}";
    assert(mcode_protocol_parse_line(s2, strlen(s2), &ev) == MCODE_PROTO_OK);
    mcode_state_on_wire_event(&st, &ev, 4000ULL, &fx);
    assert(st.is_streaming == false);
    assert(st.stats.total_xp == 65U); // +30 XP awarded cleanly once at stream end!
    assert(st.detail_line_count >= 3U);

    // Verify 6+ page (>36 lines) long reply via "reply" field is completely paginated without 3-page cutoff!
    char long_json[2400];
    size_t pos = (size_t)snprintf(
        long_json, sizeof(long_json),
        "{\"running\":0,\"streaming\":false,\"messages\":[{\"role\":\"assistant\",\"text\":\"摘要\"}],\"reply\":\"");
    for (int i = 0; i < 42; ++i) {
        pos += (size_t)snprintf(long_json + pos, sizeof(long_json) - pos,
                                "第%02d行漕河泾美食与航班完整详情展示。", i + 1);
    }
    (void)snprintf(long_json + pos, sizeof(long_json) - pos, "\"}");
    assert(mcode_protocol_parse_line(long_json, strlen(long_json), &ev) == MCODE_PROTO_OK);
    mcode_state_on_wire_event(&st, &ev, 4100ULL, &fx);
    assert(mcode_state_detail_total_pages(&st) >= 7U);

    // Tap OK to return to Home Stage
    mcode_state_on_key(&st, MCODE_KEY_OK_CLICK, 4200ULL, &fx);
    assert(st.view == MCODE_VIEW_HOME);
}

static void test_ask_user_question_card_and_multistep(void)
{
    mcode_app_state_t st;
    mcode_state_effects_t fx;
    mcode_state_init(&st, NULL, NULL, 1000ULL);
    mcode_state_on_ble_connected(&st, 1100ULL, &fx);
    // Even with auto_approve=true ("始终允许"), ask_user MUST pop MCODE_VIEW_QUESTION!
    assert(st.settings.auto_approve == true);

    mcode_wire_event_t ev;
    const char *hb_ask1 =
        "{\"running\":1,\"waiting\":1,\"streaming\":false,"
        "\"messages\":[{\"role\":\"assistant\",\"text\":\"发出去前先跟你确认一下。\"}],"
        "\"ask\":{\"id\":\"ask_feishu_01\",\"step_id\":\"q1_send\","
        "\"title\":\"发送确认\","
        "\"q\":\"要用你的飞书账号给「小宸」发送消息：这是我用 AI Passport 发来的。现在确认发出吗？\","
        "\"opts\":[{\"id\":\"opt_yes\",\"label\":\"确认立即发送\"},"
        "{\"id\":\"opt_no\",\"label\":\"先不发，我再改改\"}]}}";
    assert(mcode_protocol_parse_line(hb_ask1, strlen(hb_ask1), &ev) == MCODE_PROTO_OK);
    assert(ev.heartbeat.ask.present == true);
    assert(ev.heartbeat.ask.option_count == 2U);

    mcode_state_on_wire_event(&st, &ev, 2000ULL, &fx);
    assert(st.view == MCODE_VIEW_QUESTION);
    assert(mcode_state_active_anim(&st, 2050ULL) == MCODE_ANIM_ATTENTION);
    assert(fx.sfx == MCODE_SFX_ALERT);
    assert(st.ask_cursor == 0U);

    // Long question (>3 lines) -> OK_LONG flips question page without prematurely submitting!
    if (mcode_state_ask_q_total_pages(&st) > 1U) {
        mcode_state_on_key(&st, MCODE_KEY_OK_LONG, 2100ULL, &fx);
        assert(st.view == MCODE_VIEW_QUESTION);
        assert(st.ask_q_page == 1U);
    }

    // Move down to option 2 ("opt_no"), then up back to option 1 ("opt_yes"), then OK_CLICK to confirm!
    mcode_state_on_key(&st, MCODE_KEY_DOWN_CLICK, 2200ULL, &fx);
    assert(st.ask_cursor == 1U);
    mcode_state_on_key(&st, MCODE_KEY_UP_CLICK, 2300ULL, &fx);
    assert(st.ask_cursor == 0U);
    mcode_state_on_key(&st, MCODE_KEY_OK_CLICK, 2400ULL, &fx);

    assert(st.view == MCODE_VIEW_HOME);
    assert(fx.send_ask_reply == true);
    assert(strcmp(fx.ask_id, "ask_feishu_01") == 0);
    assert(strcmp(fx.ask_step_id, "q1_send") == 0);
    assert(strcmp(fx.ask_option_id, "opt_yes") == 0);
    assert(fx.ask_option_idx == 0);

    char wire_tx[256];
    int n = mcode_protocol_format_ask_reply(
        wire_tx, sizeof(wire_tx), fx.ask_id, fx.ask_step_id, fx.ask_option_id, fx.ask_option_idx);
    assert(n > 0);
    assert(strstr(wire_tx, "\"cmd\":\"ask_reply\"") != NULL);
    assert(strstr(wire_tx, "\"option_id\":\"opt_yes\"") != NULL);

    // Duplicate heartbeat for same step "ask_feishu_01:q1_send" is ignored while in-flight
    mcode_state_on_wire_event(&st, &ev, 2500ULL, &fx);
    assert(st.view == MCODE_VIEW_HOME);

    // Multi-step Step 2 ("ask_feishu_01:q2_urgent") immediately pops up!
    const char *hb_ask2 =
        "{\"running\":1,\"waiting\":1,\"ask\":{\"id\":\"ask_feishu_01\",\"step_id\":\"q2_urgent\","
        "\"title\":\"(2/2) 加急设置\",\"q\":\"需要同时给小宸发应用内加急提醒吗？\","
        "\"opts\":[{\"id\":\"u_no\",\"label\":\"普通发送即可\"},{\"id\":\"u_yes\",\"label\":\"顺便加急\"}]}}";
    assert(mcode_protocol_parse_line(hb_ask2, strlen(hb_ask2), &ev) == MCODE_PROTO_OK);
    mcode_state_on_wire_event(&st, &ev, 2800ULL, &fx);
    assert(st.view == MCODE_VIEW_QUESTION);

    // Long-press UP/DOWN (MENU_LONG) dismisses the question cleanly (idx = -1)
    mcode_state_on_key(&st, MCODE_KEY_MENU_LONG, 3000ULL, &fx);
    assert(st.view == MCODE_VIEW_HOME);
    assert(fx.send_ask_reply == true);
    assert(fx.ask_option_idx == -1);
}

static void test_big_stage_sprites_render(void)
{
    uint16_t buf[MCODE_SPRITE_W * MCODE_SPRITE_H];
    for (unsigned p = 0U; p < (unsigned)MCODE_PERSONA_COUNT; ++p) {
        for (unsigned a = 0U; a < (unsigned)MCODE_ANIM_COUNT; ++a) {
            memset(buf, 0, sizeof(buf));
            mcode_sprite_render(buf, (mcode_persona_t)p, (mcode_anim_state_t)a, 2U, 75U);
            size_t non_sky = 0U;
            for (size_t i = 0U; i < MCODE_SPRITE_W * MCODE_SPRITE_H; ++i) {
                if (buf[i] != buf[0]) non_sky++;
            }
            assert(non_sky > 800U);
        }
    }
}

int main(void)
{
    test_adpcm_and_voice_packets();
    test_streaming_speech_and_detail_autofollow();
    test_ask_user_question_card_and_multistep();
    test_big_stage_sprites_render();
    printf("test_mcode_buddy: PASS\n");
    return 0;
}
