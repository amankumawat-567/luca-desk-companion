idf_component_register(
    SRCS "cheeko_noi.c" "eye_model.c" "eye_draw.c" "anim_timeline.c" "mood_scheduler.c" "mood_player.c" "shake_detector.c" "gesture.c" "settings.c" "ui.c" "zzz.c" "sound_synth.c"
    INCLUDE_DIRS "."
    REQUIRES driver esp_lcd esp_timer esp_lcd_jd9853 esp_lvgl_port lvgl nvs_flash
)

# The per-pixel eye rasteriser and per-sample synth are the hot loops; the project default is -Og.
set_source_files_properties(eye_draw.c sound_synth.c PROPERTIES COMPILE_OPTIONS -O2)

# idf.py -DNOI_SELFTEST=1 build — fakes pats and shakes; see cheeko_noi.c.
if(NOI_SELFTEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE NOI_SELFTEST=1)
endif()

# idf.py -DNOI_SLEEP_AFTER_MS=10000 build — falls asleep sooner, to look at it.
if(NOI_SLEEP_AFTER_MS)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE SLEEP_AFTER_MS=${NOI_SLEEP_AFTER_MS}u)
endif()
