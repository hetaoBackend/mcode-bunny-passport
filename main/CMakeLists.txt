idf_component_register(
    SRCS "main.c"
         "mcode_buddy_adpcm.c"
         "mcode_buddy_line.c"
         "mcode_buddy_protocol.c"
         "mcode_buddy_state.c"
         "mcode_buddy_sprites.c"
         "mcode_buddy_store.c"
         "mcode_buddy_sfx.c"
         "mcode_buddy_ble.c"
         "mcode_buddy_ui.c"
         "../assets/fonts/mcode_font_14.c"
         "../assets/fonts/mcode_font_18.c"
    INCLUDE_DIRS "."
    REQUIRES bsp bt esp_hw_support esp_timer nvs_flash
)
