idf_component_register(
    SRCS "cheeko_luca.c" "eye_model.c" "eye_draw.c" "anim_timeline.c" "mood_scheduler.c" "mood_player.c" "shake_detector.c" "gesture.c" "focus_timer.c" "clock.c" "wifi_time.c" "fonts/luca_digits_82.c" "fonts/luca_digits_72.c" "settings.c" "ui.c" "zzz.c" "dice.c" "sound_synth.c"
    INCLUDE_DIRS "."
    REQUIRES driver esp_lcd esp_timer esp_lcd_jd9853 esp_lvgl_port lvgl nvs_flash esp_wifi esp_netif esp_event esp_http_server lwip
    EMBED_TXTFILES "setup.html"
)

# idf.py -DLUCA_SELFTEST=1 build — runs a script instead of waiting for
# touches (2: only its timer part); see cheeko_luca.c.
if(LUCA_SELFTEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE LUCA_SELFTEST=${LUCA_SELFTEST})
endif()

# idf.py -DLUCA_SLEEP_AFTER_MS=10000 build — falls asleep sooner, to look at it.
if(LUCA_SLEEP_AFTER_MS)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE SLEEP_AFTER_MS=${LUCA_SLEEP_AFTER_MS}u)
endif()
