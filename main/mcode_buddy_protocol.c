// main/mcode_buddy_protocol.c
#include "mcode_buddy_protocol.h"
#include "mcode_buddy_adpcm.h"
#include <stdio.h>
#include <string.h>

size_t mcode_utf8_copy_trunc(char *dst, size_t dst_size, const char *src, size_t src_len)
{
    if (!dst || dst_size == 0U) return 0U;
    dst[0] = '\0';
    if (!src || src_len == 0U) return 0U;

    const size_t max_bytes = dst_size - 1U;
    size_t i = 0U;
    size_t safe_end = 0U;

    while (i < src_len && i < max_bytes) {
        const uint8_t b = (uint8_t)src[i];
        size_t seq_len = 0U;
        if (b == 0U) break;
        else if ((b & 0x80U) == 0U) seq_len = 1U;
        else if ((b & 0xE0U) == 0xC0U) seq_len = 2U;
        else if ((b & 0xF0U) == 0xE0U) seq_len = 3U;
        else if ((b & 0xF8U) == 0xF0U) seq_len = 4U;
        else { i++; continue; }

        if (i + seq_len > src_len || safe_end + seq_len > max_bytes) break;
        bool valid_cont = true;
        for (size_t k = 1U; k < seq_len; ++k) {
            if (((uint8_t)src[i + k] & 0xC0U) != 0x80U) {
                valid_cont = false;
                break;
            }
        }
        if (!valid_cont) { i++; continue; }
        for (size_t k = 0U; k < seq_len; ++k) {
            char ch = src[i + k];
            if (ch == '\r' || ch == '\t') ch = ' ';
            dst[safe_end++] = ch;
        }
        i += seq_len;
    }
    dst[safe_end] = '\0';
    return safe_end;
}

typedef struct {
    const char *src;
    size_t len;
    size_t pos;
} json_cursor_t;

static void json_skip_ws(json_cursor_t *c)
{
    while (c->pos < c->len) {
        const char ch = c->src[c->pos];
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') c->pos++;
        else break;
    }
}

static int hex_val(char ch)
{
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return 10 + (ch - 'a');
    if (ch >= 'A' && ch <= 'F') return 10 + (ch - 'A');
    return -1;
}

static bool parse_u16_hex(json_cursor_t *c, uint16_t *out)
{
    if (c->pos + 4U > c->len) return false;
    uint16_t v = 0U;
    for (size_t i = 0U; i < 4U; ++i) {
        int d = hex_val(c->src[c->pos + i]);
        if (d < 0) return false;
        v = (uint16_t)((v << 4U) | (uint16_t)d);
    }
    c->pos += 4U;
    *out = v;
    return true;
}

static void append_utf8_cp(char *dst, size_t dst_cap, size_t *out_len, uint32_t cp, bool keep_nl)
{
    if (!dst || dst_cap == 0U) return;
    char tmp[4];
    size_t n = 0U;
    if (cp <= 0x7FU) {
        char ch = (char)cp;
        if (ch == '\r' || ch == '\t') ch = ' ';
        if (ch == '\n' && !keep_nl) ch = ' ';
        tmp[0] = ch;
        n = 1U;
    } else if (cp <= 0x7FFU) {
        tmp[0] = (char)(0xC0U | ((cp >> 6U) & 0x1FU));
        tmp[1] = (char)(0x80U | (cp & 0x3FU));
        n = 2U;
    } else if (cp <= 0xFFFFU) {
        tmp[0] = (char)(0xE0U | ((cp >> 12U) & 0x0FU));
        tmp[1] = (char)(0x80U | ((cp >> 6U) & 0x3FU));
        tmp[2] = (char)(0x80U | (cp & 0x3FU));
        n = 3U;
    } else if (cp <= 0x10FFFFU) {
        tmp[0] = (char)(0xF0U | ((cp >> 18U) & 0x07U));
        tmp[1] = (char)(0x80U | ((cp >> 12U) & 0x3FU));
        tmp[2] = (char)(0x80U | ((cp >> 6U) & 0x3FU));
        tmp[3] = (char)(0x80U | (cp & 0x3FU));
        n = 4U;
    }
    if (n > 0U && *out_len + n < dst_cap) {
        memcpy(dst + *out_len, tmp, n);
        *out_len += n;
        dst[*out_len] = '\0';
    }
}

static bool json_parse_string_ex(json_cursor_t *c, char *dst, size_t dst_cap, bool keep_nl)
{
    json_skip_ws(c);
    if (c->pos >= c->len || c->src[c->pos] != '"') return false;
    c->pos++;

    size_t out_len = 0U;
    if (dst && dst_cap > 0U) dst[0] = '\0';

    while (c->pos < c->len) {
        const uint8_t ch = (uint8_t)c->src[c->pos++];
        if (ch == '"') return true;
        if (ch < 0x20U) return false;
        if (ch == '\\') {
            if (c->pos >= c->len) return false;
            const char esc = c->src[c->pos++];
            switch (esc) {
            case '"':
            case '\\':
            case '/':
                append_utf8_cp(dst, dst_cap, &out_len, (uint32_t)esc, keep_nl);
                break;
            case 'n':
                append_utf8_cp(dst, dst_cap, &out_len, keep_nl ? '\n' : ' ', keep_nl);
                break;
            case 'b':
            case 'f':
            case 'r':
            case 't':
                append_utf8_cp(dst, dst_cap, &out_len, ' ', keep_nl);
                break;
            case 'u': {
                uint16_t u1 = 0U;
                if (!parse_u16_hex(c, &u1)) return false;
                uint32_t cp = u1;
                if (u1 >= 0xD800U && u1 <= 0xDBFFU) {
                    if (c->pos + 2U <= c->len && c->src[c->pos] == '\\' && c->src[c->pos + 1U] == 'u') {
                        c->pos += 2U;
                        uint16_t u2 = 0U;
                        if (!parse_u16_hex(c, &u2) || u2 < 0xDC00U || u2 > 0xDFFFU) return false;
                        cp = 0x10000U + (((uint32_t)(u1 - 0xD800U) << 10U) | (uint32_t)(u2 - 0xDC00U));
                    } else {
                        return false;
                    }
                } else if (u1 >= 0xDC00U && u1 <= 0xDFFFU) {
                    return false;
                }
                append_utf8_cp(dst, dst_cap, &out_len, cp, keep_nl);
                break;
            }
            default:
                return false;
            }
        } else {
            size_t seq_len = 1U;
            if ((ch & 0x80U) == 0U) seq_len = 1U;
            else if ((ch & 0xE0U) == 0xC0U) seq_len = 2U;
            else if ((ch & 0xF0U) == 0xE0U) seq_len = 3U;
            else if ((ch & 0xF8U) == 0xF0U) seq_len = 4U;
            else return false;

            if (c->pos - 1U + seq_len > c->len) return false;
            for (size_t k = 1U; k < seq_len; ++k) {
                if (((uint8_t)c->src[c->pos - 1U + k] & 0xC0U) != 0x80U) return false;
            }
            if (dst && dst_cap > 0U && out_len + seq_len < dst_cap) {
                memcpy(dst + out_len, c->src + c->pos - 1U, seq_len);
                out_len += seq_len;
                dst[out_len] = '\0';
            }
            c->pos += (seq_len - 1U);
        }
    }
    return false;
}

static bool json_parse_string(json_cursor_t *c, char *dst, size_t dst_cap)
{
    return json_parse_string_ex(c, dst, dst_cap, false);
}

static bool json_parse_bool(json_cursor_t *c, bool *out_val)
{
    json_skip_ws(c);
    if (c->pos + 4U <= c->len && memcmp(c->src + c->pos, "true", 4U) == 0) {
        c->pos += 4U;
        if (out_val) *out_val = true;
        return true;
    }
    if (c->pos + 5U <= c->len && memcmp(c->src + c->pos, "false", 5U) == 0) {
        c->pos += 5U;
        if (out_val) *out_val = false;
        return true;
    }
    return false;
}

static bool json_parse_int64(json_cursor_t *c, int64_t *out_val)
{
    json_skip_ws(c);
    if (c->pos >= c->len) return false;
    bool neg = false;
    if (c->src[c->pos] == '-') { neg = true; c->pos++; }
    if (c->pos >= c->len || c->src[c->pos] < '0' || c->src[c->pos] > '9') return false;
    uint64_t acc = 0ULL;
    while (c->pos < c->len && c->src[c->pos] >= '0' && c->src[c->pos] <= '9') {
        const uint64_t digit = (uint64_t)(c->src[c->pos] - '0');
        if (acc <= (UINT64_MAX - digit) / 10ULL) acc = acc * 10ULL + digit;
        c->pos++;
    }
    if (c->pos < c->len && c->src[c->pos] == '.') {
        c->pos++;
        while (c->pos < c->len && c->src[c->pos] >= '0' && c->src[c->pos] <= '9') c->pos++;
    }
    if (out_val) *out_val = neg ? -(int64_t)acc : (int64_t)acc;
    return true;
}

static bool json_skip_value(json_cursor_t *c, unsigned depth)
{
    if (depth > 16U) return false;
    json_skip_ws(c);
    if (c->pos >= c->len) return false;
    const char ch = c->src[c->pos];
    if (ch == '"') return json_parse_string(c, NULL, 0U);
    if (ch == '-' || (ch >= '0' && ch <= '9')) return json_parse_int64(c, NULL);
    if (ch == 't' && c->pos + 4U <= c->len && memcmp(c->src + c->pos, "true", 4U) == 0) { c->pos += 4U; return true; }
    if (ch == 'f' && c->pos + 5U <= c->len && memcmp(c->src + c->pos, "false", 5U) == 0) { c->pos += 5U; return true; }
    if (ch == 'n' && c->pos + 4U <= c->len && memcmp(c->src + c->pos, "null", 4U) == 0) { c->pos += 4U; return true; }
    if (ch == '[') {
        c->pos++;
        json_skip_ws(c);
        if (c->pos < c->len && c->src[c->pos] == ']') { c->pos++; return true; }
        for (;;) {
            if (!json_skip_value(c, depth + 1U)) return false;
            json_skip_ws(c);
            if (c->pos >= c->len) return false;
            if (c->src[c->pos] == ']') { c->pos++; return true; }
            if (c->src[c->pos] != ',') return false;
            c->pos++;
        }
    }
    if (ch == '{') {
        c->pos++;
        json_skip_ws(c);
        if (c->pos < c->len && c->src[c->pos] == '}') { c->pos++; return true; }
        for (;;) {
            if (!json_parse_string(c, NULL, 0U)) return false;
            json_skip_ws(c);
            if (c->pos >= c->len || c->src[c->pos] != ':') return false;
            c->pos++;
            if (!json_skip_value(c, depth + 1U)) return false;
            json_skip_ws(c);
            if (c->pos >= c->len) return false;
            if (c->src[c->pos] == '}') { c->pos++; return true; }
            if (c->src[c->pos] != ',') return false;
            c->pos++;
        }
    }
    return false;
}

static bool parse_prompt_obj(json_cursor_t *c, mcode_prompt_t *prompt)
{
    json_skip_ws(c);
    if (c->pos >= c->len) return false;
    if (c->src[c->pos] == 'n' && c->pos + 4U <= c->len && memcmp(c->src + c->pos, "null", 4U) == 0) {
        c->pos += 4U;
        memset(prompt, 0, sizeof(*prompt));
        return true;
    }
    if (c->src[c->pos] != '{') return false;
    c->pos++;
    memset(prompt, 0, sizeof(*prompt));
    json_skip_ws(c);
    if (c->pos < c->len && c->src[c->pos] == '}') { c->pos++; return true; }

    char key[24];
    for (;;) {
        if (!json_parse_string(c, key, sizeof(key))) return false;
        json_skip_ws(c);
        if (c->pos >= c->len || c->src[c->pos] != ':') return false;
        c->pos++;
        if (strcmp(key, "id") == 0) {
            if (!json_parse_string(c, prompt->id, sizeof(prompt->id))) return false;
        } else if (strcmp(key, "tool") == 0) {
            if (!json_parse_string(c, prompt->tool, sizeof(prompt->tool))) return false;
        } else if (strcmp(key, "hint") == 0) {
            if (!json_parse_string(c, prompt->hint, sizeof(prompt->hint))) return false;
        } else {
            if (!json_skip_value(c, 2U)) return false;
        }
        json_skip_ws(c);
        if (c->pos >= c->len) return false;
        if (c->src[c->pos] == '}') {
            c->pos++;
            prompt->present = (prompt->id[0] != '\0' && prompt->tool[0] != '\0');
            return true;
        }
        if (c->src[c->pos] != ',') return false;
        c->pos++;
    }
}

static bool parse_ask_opts_array(json_cursor_t *c, mcode_question_t *ask)
{
    json_skip_ws(c);
    if (c->pos >= c->len || c->src[c->pos] != '[') return false;
    c->pos++;
    ask->option_count = 0U;
    json_skip_ws(c);
    if (c->pos < c->len && c->src[c->pos] == ']') { c->pos++; return true; }

    for (;;) {
        json_skip_ws(c);
        if (c->pos >= c->len) return false;
        if (c->src[c->pos] == '{' && ask->option_count < MCODE_ASK_MAX_OPTIONS) {
            c->pos++;
            mcode_ask_option_t opt = {0};
            json_skip_ws(c);
            if (c->pos < c->len && c->src[c->pos] == '}') {
                c->pos++;
            } else {
                char key[24];
                for (;;) {
                    if (!json_parse_string(c, key, sizeof(key))) return false;
                    json_skip_ws(c);
                    if (c->pos >= c->len || c->src[c->pos] != ':') return false;
                    c->pos++;
                    if (strcmp(key, "id") == 0) {
                        if (!json_parse_string(c, opt.id, sizeof(opt.id))) return false;
                    } else if (strcmp(key, "label") == 0) {
                        if (!json_parse_string(c, opt.label, sizeof(opt.label))) return false;
                    } else {
                        if (!json_skip_value(c, 4U)) return false;
                    }
                    json_skip_ws(c);
                    if (c->pos >= c->len) return false;
                    if (c->src[c->pos] == '}') { c->pos++; break; }
                    if (c->src[c->pos] != ',') return false;
                    c->pos++;
                }
            }
            if (opt.label[0] != '\0') {
                if (opt.id[0] == '\0') {
                    (void)snprintf(opt.id, sizeof(opt.id), "opt_%u",
                                   (unsigned)(ask->option_count + 1U));
                }
                ask->options[ask->option_count++] = opt;
            }
        } else {
            if (!json_skip_value(c, 3U)) return false;
        }
        json_skip_ws(c);
        if (c->pos >= c->len) return false;
        if (c->src[c->pos] == ']') { c->pos++; return true; }
        if (c->src[c->pos] != ',') return false;
        c->pos++;
    }
}

static bool parse_ask_obj(json_cursor_t *c, mcode_question_t *ask)
{
    json_skip_ws(c);
    if (c->pos >= c->len) return false;
    if (c->src[c->pos] == 'n' && c->pos + 4U <= c->len && memcmp(c->src + c->pos, "null", 4U) == 0) {
        c->pos += 4U;
        memset(ask, 0, sizeof(*ask));
        return true;
    }
    if (c->src[c->pos] != '{') return false;
    c->pos++;
    memset(ask, 0, sizeof(*ask));
    json_skip_ws(c);
    if (c->pos < c->len && c->src[c->pos] == '}') { c->pos++; return true; }

    char key[24];
    for (;;) {
        if (!json_parse_string(c, key, sizeof(key))) return false;
        json_skip_ws(c);
        if (c->pos >= c->len || c->src[c->pos] != ':') return false;
        c->pos++;
        if (strcmp(key, "id") == 0) {
            if (!json_parse_string(c, ask->id, sizeof(ask->id))) return false;
        } else if (strcmp(key, "step_id") == 0) {
            if (!json_parse_string(c, ask->step_id, sizeof(ask->step_id))) return false;
        } else if (strcmp(key, "title") == 0) {
            if (!json_parse_string(c, ask->title, sizeof(ask->title))) return false;
        } else if (strcmp(key, "q") == 0 || strcmp(key, "question") == 0) {
            if (!json_parse_string_ex(c, ask->question, sizeof(ask->question), true)) return false;
        } else if (strcmp(key, "opts") == 0 || strcmp(key, "options") == 0) {
            if (!parse_ask_opts_array(c, ask)) return false;
        } else {
            if (!json_skip_value(c, 2U)) return false;
        }
        json_skip_ws(c);
        if (c->pos >= c->len) return false;
        if (c->src[c->pos] == '}') {
            c->pos++;
            ask->present = (ask->id[0] != '\0' &&
                            ask->question[0] != '\0' &&
                            ask->option_count > 0U);
            return true;
        }
        if (c->src[c->pos] != ',') return false;
        c->pos++;
    }
}

static bool parse_messages_array(json_cursor_t *c, mcode_heartbeat_t *hb)
{
    json_skip_ws(c);
    if (c->pos >= c->len || c->src[c->pos] != '[') return false;
    c->pos++;
    hb->message_count = 0U;
    json_skip_ws(c);
    if (c->pos < c->len && c->src[c->pos] == ']') { c->pos++; return true; }

    for (;;) {
        json_skip_ws(c);
        if (c->pos >= c->len) return false;
        if (c->src[c->pos] == '{' && hb->message_count < MCODE_MAX_MESSAGES) {
            c->pos++;
            mcode_chat_msg_t msg = { .role = MCODE_ROLE_ASSISTANT };
            json_skip_ws(c);
            if (c->pos < c->len && c->src[c->pos] == '}') {
                c->pos++;
            } else {
                char key[24];
                for (;;) {
                    if (!json_parse_string(c, key, sizeof(key))) return false;
                    json_skip_ws(c);
                    if (c->pos >= c->len || c->src[c->pos] != ':') return false;
                    c->pos++;
                    if (strcmp(key, "role") == 0) {
                        char role_str[16] = {0};
                        if (!json_parse_string(c, role_str, sizeof(role_str))) return false;
                        msg.role = (strcmp(role_str, "user") == 0 || strcmp(role_str, "u") == 0)
                                       ? MCODE_ROLE_USER
                                       : MCODE_ROLE_ASSISTANT;
                    } else if (strcmp(key, "text") == 0) {
                        if (!json_parse_string_ex(c, msg.text, sizeof(msg.text), true)) return false;
                    } else {
                        if (!json_skip_value(c, 3U)) return false;
                    }
                    json_skip_ws(c);
                    if (c->pos >= c->len) return false;
                    if (c->src[c->pos] == '}') { c->pos++; break; }
                    if (c->src[c->pos] != ',') return false;
                    c->pos++;
                }
            }
            if (msg.text[0] != '\0') {
                hb->messages[hb->message_count++] = msg;
            }
        } else {
            if (!json_skip_value(c, 2U)) return false;
        }
        json_skip_ws(c);
        if (c->pos >= c->len) return false;
        if (c->src[c->pos] == ']') { c->pos++; return true; }
        if (c->src[c->pos] != ',') return false;
        c->pos++;
    }
}

int mcode_protocol_parse_line(const char *json, size_t length, mcode_wire_event_t *out_event)
{
    if (!json || !out_event || length == 0U) return MCODE_PROTO_ERR_MALFORMED;
    memset(out_event, 0, sizeof(*out_event));

    json_cursor_t c = { .src = json, .len = length, .pos = 0U };
    json_skip_ws(&c);
    if (c.pos >= c.len || c.src[c.pos] != '{') return MCODE_PROTO_ERR_MALFORMED;
    c.pos++;
    json_skip_ws(&c);
    if (c.pos < c.len && c.src[c.pos] == '}') return MCODE_PROTO_ERR_UNKNOWN;

    bool has_cmd = false;
    bool has_time = false;
    bool has_hb = false;
    char cmd_val[MCODE_CMD_NAME_MAX] = {0};
    mcode_heartbeat_t *hb = &out_event->heartbeat;

    char key[32];
    for (;;) {
        if (!json_parse_string(&c, key, sizeof(key))) return MCODE_PROTO_ERR_MALFORMED;
        json_skip_ws(&c);
        if (c.pos >= c.len || c.src[c.pos] != ':') return MCODE_PROTO_ERR_MALFORMED;
        c.pos++;

        if (strcmp(key, "cmd") == 0) {
            if (!json_parse_string(&c, cmd_val, sizeof(cmd_val))) return MCODE_PROTO_ERR_MALFORMED;
            has_cmd = true;
        } else if (strcmp(key, "time") == 0) {
            if (!json_skip_value(&c, 1U)) return MCODE_PROTO_ERR_MALFORMED;
            has_time = true;
        } else if (strcmp(key, "spaces_count") == 0 || strcmp(key, "total") == 0) {
            int64_t v = 0;
            if (!json_parse_int64(&c, &v) || v < 0) return MCODE_PROTO_ERR_MALFORMED;
            hb->active_spaces = (uint32_t)v;
            has_hb = true;
        } else if (strcmp(key, "running") == 0) {
            int64_t v = 0;
            if (!json_parse_int64(&c, &v) || v < 0) return MCODE_PROTO_ERR_MALFORMED;
            hb->running_tasks = (uint32_t)v;
            has_hb = true;
        } else if (strcmp(key, "waiting") == 0) {
            int64_t v = 0;
            if (!json_parse_int64(&c, &v) || v < 0) return MCODE_PROTO_ERR_MALFORMED;
            hb->waiting_tasks = (uint32_t)v;
            has_hb = true;
        } else if (strcmp(key, "streaming") == 0) {
            if (!json_parse_bool(&c, &hb->streaming)) return MCODE_PROTO_ERR_MALFORMED;
            has_hb = true;
        } else if (strcmp(key, "messages") == 0) {
            if (!parse_messages_array(&c, hb)) return MCODE_PROTO_ERR_MALFORMED;
            has_hb = true;
        } else if (strcmp(key, "reply") == 0) {
            if (!json_parse_string_ex(&c, hb->fallback_reply, sizeof(hb->fallback_reply), true)) {
                return MCODE_PROTO_ERR_MALFORMED;
            }
            has_hb = true;
        } else if (strcmp(key, "prompt") == 0) {
            if (!parse_prompt_obj(&c, &hb->prompt)) return MCODE_PROTO_ERR_MALFORMED;
            has_hb = true;
        } else if (strcmp(key, "ask") == 0) {
            if (!parse_ask_obj(&c, &hb->ask)) return MCODE_PROTO_ERR_MALFORMED;
            has_hb = true;
        } else {
            if (!json_skip_value(&c, 1U)) return MCODE_PROTO_ERR_MALFORMED;
        }

        json_skip_ws(&c);
        if (c.pos >= c.len) return MCODE_PROTO_ERR_MALFORMED;
        if (c.src[c.pos] == '}') { c.pos++; break; }
        if (c.src[c.pos] != ',') return MCODE_PROTO_ERR_MALFORMED;
        c.pos++;
    }

    json_skip_ws(&c);
    if (c.pos != c.len) return MCODE_PROTO_ERR_MALFORMED;

    if (has_cmd) {
        mcode_utf8_copy_trunc(out_event->cmd_name, sizeof(out_event->cmd_name),
                              cmd_val, strlen(cmd_val));
        if (strcmp(cmd_val, "status") == 0) {
            out_event->type = MCODE_EVT_CMD_STATUS;
            return MCODE_PROTO_OK;
        }
        if (strcmp(cmd_val, "unpair") == 0) {
            out_event->type = MCODE_EVT_CMD_UNPAIR;
            return MCODE_PROTO_OK;
        }
        out_event->type = MCODE_EVT_CMD_UNSUPPORTED;
        return MCODE_PROTO_OK;
    }
    if (has_time && !has_hb) {
        out_event->type = MCODE_EVT_TIME_SYNC;
        return MCODE_PROTO_OK;
    }
    if (has_hb) {
        if (hb->message_count == 0U && hb->fallback_reply[0] != '\0') {
            hb->messages[0].role = MCODE_ROLE_ASSISTANT;
            mcode_utf8_copy_trunc(hb->messages[0].text, sizeof(hb->messages[0].text),
                                  hb->fallback_reply, strlen(hb->fallback_reply));
            hb->message_count = 1U;
        }
        out_event->type = MCODE_EVT_HEARTBEAT;
        return MCODE_PROTO_OK;
    }
    return MCODE_PROTO_ERR_UNKNOWN;
}

static bool append_raw(char *buf, size_t cap, size_t *pos, const char *s)
{
    const size_t n = strlen(s);
    if (*pos + n >= cap) return false;
    memcpy(buf + *pos, s, n);
    *pos += n;
    buf[*pos] = '\0';
    return true;
}

static bool append_json_escaped(char *buf, size_t cap, size_t *pos, const char *s)
{
    if (!append_raw(buf, cap, pos, "\"")) return false;
    if (s) {
        for (size_t i = 0U; s[i] != '\0'; ++i) {
            const uint8_t ch = (uint8_t)s[i];
            if (ch == '"' || ch == '\\') {
                char esc[3] = { '\\', (char)ch, '\0' };
                if (!append_raw(buf, cap, pos, esc)) return false;
            } else if (ch < 0x20U) {
                char uesc[7];
                (void)snprintf(uesc, sizeof(uesc), "\\u%04x", (unsigned)ch);
                if (!append_raw(buf, cap, pos, uesc)) return false;
            } else {
                if (*pos + 1U >= cap) return false;
                buf[(*pos)++] = (char)ch;
                buf[*pos] = '\0';
            }
        }
    }
    return append_raw(buf, cap, pos, "\"");
}

int mcode_protocol_format_permission(char *buf, size_t buf_size, const char *prompt_id,
                                     mcode_decision_t decision)
{
    if (!buf || buf_size < 32U || !prompt_id || prompt_id[0] == '\0') return -1;
    size_t pos = 0U;
    buf[0] = '\0';
    const char *dec_str = (decision == MCODE_DECISION_ALWAYS) ? "always"
                        : (decision == MCODE_DECISION_ONCE)   ? "once"
                                                              : "deny";
    if (!append_raw(buf, buf_size, &pos, "{\"cmd\":\"permission\",\"id\":") ||
        !append_json_escaped(buf, buf_size, &pos, prompt_id) ||
        !append_raw(buf, buf_size, &pos, ",\"decision\":") ||
        !append_json_escaped(buf, buf_size, &pos, dec_str) ||
        !append_raw(buf, buf_size, &pos, "}\n")) {
        return -1;
    }
    return (int)pos;
}

int mcode_protocol_format_ask_reply(char *buf, size_t buf_size,
                                    const char *ask_id, const char *step_id,
                                    const char *option_id, int option_idx)
{
    if (!buf || buf_size < 48U || !ask_id || ask_id[0] == '\0') return -1;
    size_t pos = 0U;
    buf[0] = '\0';
    char idx_chunk[32];
    (void)snprintf(idx_chunk, sizeof(idx_chunk), ",\"idx\":%d}\n", option_idx);
    if (!append_raw(buf, buf_size, &pos, "{\"cmd\":\"ask_reply\",\"id\":") ||
        !append_json_escaped(buf, buf_size, &pos, ask_id) ||
        !append_raw(buf, buf_size, &pos, ",\"step_id\":") ||
        !append_json_escaped(buf, buf_size, &pos, step_id ? step_id : "") ||
        !append_raw(buf, buf_size, &pos, ",\"option_id\":") ||
        !append_json_escaped(buf, buf_size, &pos, option_id ? option_id : "") ||
        !append_raw(buf, buf_size, &pos, idx_chunk)) {
        return -1;
    }
    return (int)pos;
}

int mcode_protocol_format_voice_begin(char *buf, size_t buf_size, uint32_t sample_rate,
                                      size_t total_adpcm_bytes, mcode_lang_t lang)
{
    if (!buf || buf_size < 96U) return -1;
    const int n = snprintf(
        buf, buf_size,
        "{\"cmd\":\"voice_begin\",\"rate\":%u,\"codec\":\"ima_adpcm\","
        "\"bytes\":%u,\"lang\":\"%s\"}\n",
        (unsigned)sample_rate, (unsigned)total_adpcm_bytes,
        lang == MCODE_LANG_EN ? "en" : "zh");
    return (n > 0 && (size_t)n < buf_size) ? n : -1;
}

int mcode_protocol_format_voice_chunk(char *buf, size_t buf_size, uint32_t seq,
                                      const uint8_t *adpcm_slice, size_t slice_len)
{
    if (!buf || !adpcm_slice || slice_len == 0U || slice_len > 144U) return -1;
    char b64[200];
    if (mcode_base64_encode(adpcm_slice, slice_len, b64, sizeof(b64)) == 0U) return -1;
    const int n = snprintf(buf, buf_size,
                           "{\"cmd\":\"voice_chunk\",\"seq\":%u,\"d\":\"%s\"}\n",
                           (unsigned)seq, b64);
    return (n > 0 && (size_t)n < buf_size) ? n : -1;
}

int mcode_protocol_format_voice_end(char *buf, size_t buf_size, uint32_t total_chunks)
{
    if (!buf || buf_size < 48U) return -1;
    const int n = snprintf(buf, buf_size,
                           "{\"cmd\":\"voice_end\",\"chunks\":%u}\n",
                           (unsigned)total_chunks);
    return (n > 0 && (size_t)n < buf_size) ? n : -1;
}

int mcode_protocol_format_ack(char *buf, size_t buf_size, const char *cmd,
                              bool ok, const char *error_msg)
{
    if (!buf || buf_size < 32U || !cmd || cmd[0] == '\0') return -1;
    size_t pos = 0U;
    buf[0] = '\0';
    if (!append_raw(buf, buf_size, &pos, "{\"ack\":") ||
        !append_json_escaped(buf, buf_size, &pos, cmd) ||
        !append_raw(buf, buf_size, &pos, ok ? ",\"ok\":true" : ",\"ok\":false")) {
        return -1;
    }
    if (!ok && error_msg && error_msg[0] != '\0') {
        if (!append_raw(buf, buf_size, &pos, ",\"error\":") ||
            !append_json_escaped(buf, buf_size, &pos, error_msg)) {
            return -1;
        }
    }
    if (!append_raw(buf, buf_size, &pos, "}\n")) return -1;
    return (int)pos;
}

int mcode_protocol_format_status(char *buf, size_t buf_size,
                                 const mcode_device_status_t *status)
{
    if (!buf || buf_size < 128U || !status) return -1;
    size_t pos = 0U;
    buf[0] = '\0';
    if (!append_raw(buf, buf_size, &pos, "{\"ack\":\"status\",\"ok\":true,\"data\":{\"app\":\"bunny-buddy\",\"name\":") ||
        !append_json_escaped(buf, buf_size, &pos, status->name) ||
        !append_raw(buf, buf_size, &pos, status->lang == MCODE_LANG_EN ? ",\"lang\":\"en\"" : ",\"lang\":\"zh\"") ||
        !append_raw(buf, buf_size, &pos, status->auto_approve ? ",\"auto\":true" : ",\"auto\":false") ||
        !append_raw(buf, buf_size, &pos, status->ble_encrypted ? ",\"sec\":true" : ",\"sec\":false")) {
        return -1;
    }
    char num_chunk[160];
    if (status->battery_valid) {
        (void)snprintf(num_chunk, sizeof(num_chunk),
                       ",\"bat\":{\"pct\":%u,\"mV\":%u}",
                       (unsigned)status->battery_pct, (unsigned)status->battery_mv);
        if (!append_raw(buf, buf_size, &pos, num_chunk)) return -1;
    }
    (void)snprintf(num_chunk, sizeof(num_chunk),
                   ",\"sys\":{\"up\":%u,\"heap\":%u}}}\n",
                   (unsigned)status->uptime_sec,
                   (unsigned)status->free_heap_bytes);
    if (!append_raw(buf, buf_size, &pos, num_chunk)) return -1;
    return (int)pos;
}
