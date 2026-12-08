// main/mcode_buddy_line.h
// Bounded newline-delimited UTF-8 JSON line accumulator for BLE NUS RX chunks.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MCODE_LINE_BUFFER_MAX 4096U

typedef struct {
    char buffer[MCODE_LINE_BUFFER_MAX];
    size_t length;
    bool discarding_overflow;
    uint32_t overflow_count;
} mcode_line_buffer_t;

typedef bool (*mcode_line_cb_t)(const char *line, size_t length, void *ctx);

void mcode_line_init(mcode_line_buffer_t *lb);
bool mcode_line_push(mcode_line_buffer_t *lb, const uint8_t *bytes, size_t count,
                     mcode_line_cb_t cb, void *ctx);
