// main/mcode_buddy_sprites.c
#include "mcode_buddy_sprites.h"

static inline uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b)
{
    return (uint16_t)((((uint16_t)r & 0xF8U) << 8U) |
                      (((uint16_t)g & 0xFCU) << 3U) |
                      (((uint16_t)b) >> 3U));
}

#define COL_SKY         rgb565(0x0B, 0x10, 0x1E)
#define COL_HORIZON     rgb565(0x13, 0x1E, 0x36)
#define COL_GRID_LINE   rgb565(0x1E, 0x31, 0x56)
#define COL_SHADOW      rgb565(0x07, 0x0A, 0x12)

#define COL_WHITE       rgb565(0xF5, 0xF8, 0xFF)
#define COL_SILVER      rgb565(0xB8, 0xC8, 0xE2)
#define COL_VISOR       rgb565(0x12, 0x17, 0x28)
#define COL_CYAN        rgb565(0x00, 0xE5, 0xFF)
#define COL_VIOLET      rgb565(0x8B, 0x5C, 0xF6)
#define COL_AMBER       rgb565(0xFF, 0xB0, 0x20)
#define COL_CORAL       rgb565(0xFF, 0x5A, 0x5F)
#define COL_CORAL_DARK  rgb565(0xB8, 0x32, 0x3C)
#define COL_EMERALD     rgb565(0x10, 0xE8, 0x98)
#define COL_PINK        rgb565(0xFF, 0x6E, 0xB8)
#define COL_GUNMETAL    rgb565(0x2E, 0x3C, 0x56)
#define COL_STEEL       rgb565(0x54, 0x6A, 0x92)
#define COL_CAT_DARK    rgb565(0x2B, 0x26, 0x50)
#define COL_CAT_BODY    rgb565(0x4C, 0x43, 0x84)

// 48x32 logical grid (3x3 physical pixels -> 144x96 big, chunky, ultra-crisp pixel art!)
static void p3(uint16_t *buf, int gx, int gy, int gw, int gh, uint16_t c)
{
    int x0 = gx * 3 < 0 ? 0 : gx * 3;
    int y0 = gy * 3 < 0 ? 0 : gy * 3;
    int x1 = (gx + gw) * 3 > (int)MCODE_SPRITE_W ? (int)MCODE_SPRITE_W : (gx + gw) * 3;
    int y1 = (gy + gh) * 3 > (int)MCODE_SPRITE_H ? (int)MCODE_SPRITE_H : (gy + gh) * 3;
    for (int py = y0; py < y1; ++py) {
        uint16_t *row = buf + (size_t)py * MCODE_SPRITE_W;
        for (int px = x0; px < x1; ++px) row[px] = c;
    }
}

static void draw_heart(uint16_t *buf, int gx, int gy, uint16_t c)
{
    p3(buf, gx + 1, gy,     1, 1, c);
    p3(buf, gx + 3, gy,     1, 1, c);
    p3(buf, gx,     gy + 1, 5, 1, c);
    p3(buf, gx + 1, gy + 2, 3, 1, c);
    p3(buf, gx + 2, gy + 3, 1, 1, c);
}

static void draw_eyes(uint16_t *buf, int lx, int rx, int ey,
                      mcode_anim_state_t anim, uint32_t frame, uint16_t col)
{
    if (anim == MCODE_ANIM_SLEEP) {
        p3(buf, lx, ey + 1, 3, 1, col);
        p3(buf, rx, ey + 1, 3, 1, col);
    } else if (anim == MCODE_ANIM_HEART || anim == MCODE_ANIM_CELEBRATE) {
        p3(buf, lx + 1, ey,     1, 1, col);
        p3(buf, lx,     ey + 1, 1, 1, col);
        p3(buf, lx + 2, ey + 1, 1, 1, col);
        p3(buf, rx + 1, ey,     1, 1, col);
        p3(buf, rx,     ey + 1, 1, 1, col);
        p3(buf, rx + 2, ey + 1, 1, 1, col);
    } else if (anim == MCODE_ANIM_BUSY) {
        p3(buf, lx,     ey,     1, 1, col);
        p3(buf, lx + 1, ey + 1, 2, 1, col);
        p3(buf, lx,     ey + 2, 1, 1, col);
        p3(buf, rx + 2, ey,     1, 1, col);
        p3(buf, rx,     ey + 1, 2, 1, col);
        p3(buf, rx + 2, ey + 2, 1, 1, col);
    } else if (anim == MCODE_ANIM_LISTENING) {
        p3(buf, lx, ey, 3, 3, COL_EMERALD);
        p3(buf, lx, ey, 1, 1, COL_WHITE);
        p3(buf, rx, ey, 3, 3, COL_EMERALD);
        p3(buf, rx, ey, 1, 1, COL_WHITE);
    } else if ((frame % 8U) == 7U) {
        p3(buf, lx, ey + 1, 3, 1, col);
        p3(buf, rx, ey + 1, 3, 1, col);
    } else {
        int look = ((frame % 6U) >= 4U) ? 1 : 0;
        p3(buf, lx + look, ey, 2, 3, col);
        p3(buf, rx + look, ey, 2, 3, col);
    }
}

static void render_bunny(uint16_t *buf, mcode_anim_state_t anim, uint32_t frame, int bob)
{
    int droop = (anim == MCODE_ANIM_SLEEP) ? 2 : 0;
    int perk = (anim == MCODE_ANIM_LISTENING && (frame % 2U)) ? -1 : 0;
    uint16_t acc = (anim == MCODE_ANIM_ATTENTION) ? COL_AMBER
                 : (anim == MCODE_ANIM_LISTENING) ? COL_EMERALD
                                                  : COL_CYAN;
    // Tall iconic Bunny ears centered at x=24
    p3(buf, 17, 2 + bob + droop + perk, 4, 8 - droop, COL_WHITE);
    p3(buf, 18, 4 + bob + droop + perk, 2, 5 - droop, COL_PINK);
    p3(buf, 27, 2 + bob + droop - perk, 4, 8 - droop, COL_WHITE);
    p3(buf, 28, 4 + bob + droop - perk, 2, 5 - droop, COL_PINK);

    // Chubby rounded head
    p3(buf, 15, 10 + bob, 18, 10, COL_WHITE);
    p3(buf, 14, 12 + bob, 20, 7,  COL_WHITE);
    p3(buf, 15, 19 + bob, 18, 2,  COL_SILVER);

    // Cyber visor + expressive eyes + rosy cheeks
    p3(buf, 16, 12 + bob, 16, 6, COL_VISOR);
    draw_eyes(buf, 18, 27, 13 + bob, anim, frame, acc);
    p3(buf, 15, 17 + bob, 2,  1, COL_PINK);
    p3(buf, 31, 17 + bob, 2,  1, COL_PINK);

    // Collar + body + glowing core + paws
    p3(buf, 17, 21 + bob, 14, 2, COL_VIOLET);
    p3(buf, 16, 23 + bob, 16, 5, COL_WHITE);
    p3(buf, 22, 24 + bob, 4,  2, acc);

    int py = (anim == MCODE_ANIM_CELEBRATE || anim == MCODE_ANIM_HEART) ? (20 + bob) : (24 + bob);
    p3(buf, 13, py, 3, 3, COL_WHITE);
    p3(buf, 32, py, 3, 3, COL_WHITE);
    p3(buf, 17, 28, 4, 2, COL_SILVER);
    p3(buf, 27, 28, 4, 2, COL_SILVER);
}

static void render_neko(uint16_t *buf, mcode_anim_state_t anim, uint32_t frame, int bob)
{
    p3(buf, 15, 6 + bob, 4, 5, COL_CAT_DARK);
    p3(buf, 16, 8 + bob, 2, 2, COL_PINK);
    p3(buf, 29, 6 + bob, 4, 5, COL_CAT_DARK);
    p3(buf, 30, 8 + bob, 2, 2, COL_PINK);

    p3(buf, 14, 10 + bob, 20, 10, COL_CAT_DARK);
    p3(buf, 15, 11 + bob, 18, 8,  COL_CAT_BODY);
    p3(buf, 11, 15 + bob, 3,  1,  COL_SILVER);
    p3(buf, 11, 17 + bob, 3,  1,  COL_SILVER);
    p3(buf, 34, 15 + bob, 3,  1,  COL_SILVER);
    p3(buf, 34, 17 + bob, 3,  1,  COL_SILVER);

    draw_eyes(buf, 18, 27, 13 + bob, anim, frame, COL_EMERALD);
    p3(buf, 23, 17 + bob, 2,  1,  COL_PINK);

    p3(buf, 16, 20 + bob, 16, 8, COL_CAT_DARK);
    p3(buf, 20, 22 + bob, 8,  5, COL_CAT_BODY);
    int sway = ((frame / 2U) % 2U == 0U) ? 0 : 2;
    p3(buf, 33, 21 + bob - sway, 3, 6, COL_CAT_BODY);
    p3(buf, 35, 19 + bob - sway, 2, 3, COL_EMERALD);
}

static void render_claw(uint16_t *buf, mcode_anim_state_t anim, uint32_t frame, int bob)
{
    int raise = (anim == MCODE_ANIM_CELEBRATE || anim == MCODE_ANIM_HEART) ? -3 : 0;
    int pinch = (anim == MCODE_ANIM_BUSY || anim == MCODE_ANIM_LISTENING) ? (int)(frame % 2U) : 0;

    p3(buf, 19, 7 + bob, 2, 4, COL_CORAL_DARK);
    p3(buf, 27, 7 + bob, 2, 4, COL_CORAL_DARK);
    p3(buf, 14, 11 + bob, 20, 11, COL_CORAL);
    p3(buf, 13, 13 + bob, 22, 8,  COL_CORAL);
    p3(buf, 16, 13 + bob, 16, 6,  COL_VISOR);
    draw_eyes(buf, 18, 27, 14 + bob, anim, frame, COL_AMBER);

    p3(buf, 7,  12 + bob + raise, 6, 4, COL_CORAL);
    p3(buf, 7,  10 + bob + raise + pinch, 4, 2, COL_AMBER);
    p3(buf, 35, 12 + bob + raise, 6, 4, COL_CORAL);
    p3(buf, 37, 10 + bob + raise + pinch, 4, 2, COL_AMBER);

    p3(buf, 15, 23, 2, 5, COL_CORAL_DARK);
    p3(buf, 19, 24, 2, 5, COL_CORAL_DARK);
    p3(buf, 27, 24, 2, 5, COL_CORAL_DARK);
    p3(buf, 31, 23, 2, 5, COL_CORAL_DARK);
}

static void render_mbot(uint16_t *buf, mcode_anim_state_t anim, uint32_t frame, int bob)
{
    uint16_t glow = (anim == MCODE_ANIM_ATTENTION) ? COL_AMBER : COL_EMERALD;
    p3(buf, 23, 4 + bob, 2, 3, COL_STEEL);
    p3(buf, 22, 2 + bob, 4, 2, (frame % 2U) ? glow : COL_CYAN);

    p3(buf, 14, 7 + bob,  20, 14, COL_STEEL);
    p3(buf, 15, 8 + bob,  18, 12, COL_GUNMETAL);
    p3(buf, 16, 10 + bob, 16, 8,  COL_VISOR);
    p3(buf, 12, 12 + bob, 2,  5,  COL_VIOLET);
    p3(buf, 34, 12 + bob, 2,  5,  COL_VIOLET);

    draw_eyes(buf, 18, 27, 12 + bob, anim, frame, glow);
    p3(buf, 21, 16 + bob, 6, 1, COL_CYAN);

    p3(buf, 17, 21 + bob, 14, 6, COL_GUNMETAL);
    p3(buf, 20 + (int)(frame % 5U), 23 + bob, 3, 2, glow);
    p3(buf, 19, 27 + bob, 3, 2, (frame % 2U) ? COL_CYAN : COL_VIOLET);
    p3(buf, 26, 27 + bob, 3, 2, (frame % 2U) ? COL_VIOLET : COL_CYAN);
}

static void render_voice_spectrum(uint16_t *buf, uint32_t frame, uint8_t mic_pct)
{
    // 10 live jumping spectrum equalizer bars flanking the character during Hold-to-Talk!
    static const uint8_t WEIGHTS[10] = { 45, 75, 100, 65, 85, 90, 70, 100, 80, 50 };
    const int xs[10] = { 2, 5, 8, 11, 14, 32, 35, 38, 41, 44 };
    const uint32_t base = mic_pct < 12U ? 18U : mic_pct;
    for (int i = 0; i < 10; ++i) {
        uint32_t wave = ((frame * 17U + (uint32_t)i * 29U) % 30U);
        uint32_t h = ((base * WEIGHTS[i]) / 100U + wave) / 14U;
        if (h < 2U) h = 2U;
        if (h > 11U) h = 11U;
        uint16_t col = (h >= 8U) ? COL_CYAN : (h >= 5U) ? COL_EMERALD : COL_VIOLET;
        p3(buf, xs[i], 30 - (int)h, 2, (int)h, col);
    }
}

void mcode_sprite_render(uint16_t *buf, mcode_persona_t persona,
                         mcode_anim_state_t anim, uint32_t frame, uint8_t mic_level_pct)
{
    if (!buf) return;

    // 1. Cyber cosmos sky + twinkling stars + perspective neon floor grid
    p3(buf, 0, 0,  48, 25, COL_SKY);
    p3(buf, 0, 25, 48, 7,  COL_HORIZON);
    p3(buf, 0, 25, 48, 1,  COL_GRID_LINE);
    for (int gx = 4; gx < 46; gx += 8) {
        p3(buf, gx, 26, 1, 6, COL_GRID_LINE);
    }
    // Twinkling stars
    p3(buf, 5,  4,  1, 1, (frame % 3U == 0U) ? COL_CYAN : COL_GRID_LINE);
    p3(buf, 11, 9,  1, 1, (frame % 4U == 1U) ? COL_WHITE : COL_GRID_LINE);
    p3(buf, 37, 5,  1, 1, (frame % 3U == 2U) ? COL_VIOLET : COL_GRID_LINE);
    p3(buf, 43, 11, 1, 1, (frame % 4U == 0U) ? COL_EMERALD : COL_GRID_LINE);

    p3(buf, 14, 28, 20, 2, COL_SHADOW);

    // 2. Character bounce & dispatch
    int bob = (anim == MCODE_ANIM_CELEBRATE) ? ((frame % 2U == 0U) ? -2 : 0)
            : (anim == MCODE_ANIM_BUSY || anim == MCODE_ANIM_LISTENING) ? ((frame % 2U == 0U) ? -1 : 0)
            : ((frame % 4U) >= 2U ? 1 : 0);

    switch (persona) {
    case MCODE_PERSONA_NEKO: render_neko(buf, anim, frame, bob); break;
    case MCODE_PERSONA_CLAW: render_claw(buf, anim, frame, bob); break;
    case MCODE_PERSONA_MBOT: render_mbot(buf, anim, frame, bob); break;
    case MCODE_PERSONA_BUNNY:
    default:                 render_bunny(buf, anim, frame, bob); break;
    }

    // 3. Foreground particles / Live Hold-to-Talk spectrum!
    if (anim == MCODE_ANIM_LISTENING) {
        render_voice_spectrum(buf, frame, mic_level_pct);
    } else if (anim == MCODE_ANIM_HEART) {
        draw_heart(buf, 5,  10 - (int)(frame % 4U), COL_PINK);
        draw_heart(buf, 38, 8 - (int)((frame + 2U) % 4U), COL_CORAL);
    } else if (anim == MCODE_ANIM_CELEBRATE) {
        p3(buf, 5,  6 + (int)(frame % 5U),       2, 2, COL_AMBER);
        p3(buf, 10, 3 + (int)((frame + 2U) % 5U), 2, 1, COL_CYAN);
        p3(buf, 36, 4 + (int)((frame + 1U) % 5U), 2, 2, COL_PINK);
        p3(buf, 42, 8 + (int)((frame + 3U) % 5U), 2, 2, COL_EMERALD);
    } else if (anim == MCODE_ANIM_SLEEP) {
        int dy = (int)(frame % 3U);
        p3(buf, 36, 8 - dy, 3, 1, COL_CYAN);
        p3(buf, 37, 9 - dy, 1, 1, COL_CYAN);
        p3(buf, 36, 10 - dy, 3, 1, COL_CYAN);
    } else if (anim == MCODE_ANIM_BUSY) {
        p3(buf, 15, 29, 18, 2, COL_VISOR);
        p3(buf, 16 + (int)((frame * 3U) % 14U), 29, 3, 1, COL_CYAN);
        p3(buf, 6,  14 - (int)(frame % 4U), 3, 1, COL_EMERALD);
        p3(buf, 39, 16 - (int)((frame + 2U) % 4U), 3, 1, COL_VIOLET);
    } else if (anim == MCODE_ANIM_ATTENTION && (frame % 2U == 0U)) {
        p3(buf, 38, 5, 4, 6, COL_AMBER);
        p3(buf, 39, 6, 2, 2, COL_SKY);
        p3(buf, 39, 9, 2, 1, COL_SKY);
    }
}
