# Includes are written from this folder: #include "face/dice.h".
# Every .c file below it is built; after adding one, run: idf.py reconfigure
file(GLOB_RECURSE SOURCES "${CMAKE_CURRENT_LIST_DIR}/*.c")

idf_component_register(
    SRCS ${SOURCES}
    INCLUDE_DIRS "."
    REQUIRES driver esp_lcd esp_timer esp_lcd_jd9853 esp_lvgl_port lvgl nvs_flash esp_wifi esp_netif esp_event esp_http_server lwip
    EMBED_TXTFILES "time/setup.html"
)

# idf.py -DLUCA_SELFTEST=1 build — runs a script instead of waiting for
# touches (2: only its timer part); see app/selftest.c.
if(LUCA_SELFTEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE LUCA_SELFTEST=${LUCA_SELFTEST})
endif()

# idf.py -DLUCA_SLEEP_AFTER_MS=10000 build — falls asleep sooner, to look at it.
if(LUCA_SLEEP_AFTER_MS)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE SLEEP_AFTER_MS=${LUCA_SLEEP_AFTER_MS}u)
endif()
