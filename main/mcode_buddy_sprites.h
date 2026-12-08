// main/mcode_buddy_sprites.h
// Big 144x96 RGB565 Cyber-Stage renderer (48x32 logical 3x3 pixel grid) for
// 4 companions (Bunny, Neko, Claw, M-Bot) + live voice spectrum equalizer bars!
#pragma once

#include "mcode_buddy_types.h"

#define MCODE_SPRITE_W 144U
#define MCODE_SPRITE_H 96U

void mcode_sprite_render(uint16_t *rgb565_buf, mcode_persona_t persona,
                         mcode_anim_state_t anim, uint32_t frame, uint8_t mic_level_pct);
