// main/mcode_buddy_ui.h
// Redesigned MCode Neon Terminal Workbench LVGL 9 UI for FoloToy AI Passport (240x320).
// Built from scratch without reusing baseline demo menus, screens, or ui_pixel shell.
#pragma once

#include "mcode_buddy_state.h"

// Must be called while holding bsp_lvgl_lock().
void mcode_ui_init(const mcode_app_state_t *initial_state, uint64_t now_ms);

// Must be called while holding bsp_lvgl_lock().
void mcode_ui_render(const mcode_app_state_t *st, uint32_t anim_frame, uint64_t now_ms);
