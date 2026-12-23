idf_component_register(
    SRCS "cheeko_noi.c" "eye_model.c" "anim_timeline.c" "mood_scheduler.c" "mood_player.c" "shake_detector.c" "settings.c" "ui.c"
    INCLUDE_DIRS "."
    REQUIRES driver esp_lcd esp_timer esp_lcd_jd9853 esp_lvgl_port lvgl nvs_flash
)

# The per-pixel eye rasteriser is the one hot loop; the project default is -Og.
set_source_files_properties(eye_model.c PROPERTIES COMPILE_OPTIONS -O2)

# idf.py -DNOI_SELFTEST=1 build — fakes pats and shakes; see cheeko_noi.c.
if(NOI_SELFTEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE NOI_SELFTEST=1)
endif()
