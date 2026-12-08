// main/mcode_buddy_line.c
#include "mcode_buddy_line.h"
#include <string.h>

void mcode_line_init(mcode_line_buffer_t *lb)
{
    if (!lb) return;
    lb->length = 0U;
    lb->discarding_overflow = false;
    lb->overflow_count = 0U;
    lb->buffer[0] = '\0';
}

bool mcode_line_push(mcode_line_buffer_t *lb, const uint8_t *bytes, size_t count,
                     mcode_line_cb_t cb, void *ctx)
{
    if (!lb || (!bytes && count > 0U)) return false;

    for (size_t i = 0U; i < count; ++i) {
        const char ch = (char)bytes[i];
        if (ch == '\n') {
            if (lb->discarding_overflow) {
                lb->discarding_overflow = false;
                lb->length = 0U;
                continue;
            }
            if (lb->length > 0U && lb->buffer[lb->length - 1U] == '\r') {
                lb->length -= 1U;
            }
            lb->buffer[lb->length] = '\0';
            const size_t ready_len = lb->length;
            lb->length = 0U;
            if (ready_len > 0U && cb) {
                if (!cb(lb->buffer, ready_len, ctx)) {
                    return false;
                }
            }
            continue;
        }

        if (lb->discarding_overflow) {
            continue;
        }
        if (lb->length + 1U >= MCODE_LINE_BUFFER_MAX) {
            lb->discarding_overflow = true;
            lb->length = 0U;
            lb->overflow_count += 1U;
            continue;
        }
        lb->buffer[lb->length++] = ch;
    }
    return true;
}
